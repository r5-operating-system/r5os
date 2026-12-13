/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: the pebbles in space, on Jolt Physics (MIT, Jorrit Rouwe;
 * docs/design/PEBBLE-3D.md, "Physics: Jolt or our own"). No gravity, and
 * nothing ever comes to rest (owner, 13 Dec 2026). The values match the
 * mockup (docs/design/pebble3d-mockup).
 */


#include "World.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <R5Pebble3D.h>

#include <OS.h>

#include <algorithm>
#include <math.h>
#include <memory>
#include <mutex>
#include <random>
#include <vector>


using namespace JPH;


namespace {

enum {
	kLayerWall = 0,
	kLayerPebble = 1,
	kLayerHandle = 2,	// the point a pebble is carried by; touches nothing
	kLayerCount = 3
};

const float kScale = 0.021f;		// metres per SVG unit: about 1.8 m across
const float kStep = 1.0f / 120.0f;	// physics runs at 120 Hz, whatever the frame rate
const float kMaxFrame = 0.1f;
const float kCruise = 2.2f;			// m/s, the slowest a drifting pebble gets
const float kSpin = 1.2f;			// rad/s, the slowest it turns
const float kWallHalf = 0.5f;
const float kWallReach = 60.0f;


struct Hit {
	uint64	serial;
	Vec3	normal;
	float	speed;
};


// A hard hit squashes the picture of a pebble along the contact normal.
// Called on Jolt's threads while the bodies are locked: only collect.
class SquashListener : public ContactListener {
public:
	virtual void OnContactAdded(const Body& body1, const Body& body2,
		const ContactManifold& manifold, ContactSettings& /*settings*/) override
	{
		RVec3 point = manifold.GetWorldSpaceContactPointOn1(0);
		Vec3 relative = body1.GetPointVelocity(point) - body2.GetPointVelocity(point);
		float speed = fabsf(relative.Dot(manifold.mWorldSpaceNormal));
		if (speed < 1.5f)
			return;
		std::lock_guard<std::mutex> guard(fLock);
		if (body1.GetUserData() != 0)
			fHits.push_back({body1.GetUserData(), manifold.mWorldSpaceNormal, speed});
		if (body2.GetUserData() != 0)
			fHits.push_back({body2.GetUserData(), manifold.mWorldSpaceNormal, speed});
	}

	void Take(std::vector<Hit>& hits)
	{
		std::lock_guard<std::mutex> guard(fLock);
		hits.swap(fHits);
		fHits.clear();
	}

private:
	std::mutex			fLock;
	std::vector<Hit>	fHits;
};


struct Pebble {
	BodyID	body;
	uint64	serial;
	Vec3	previousPosition;
	Vec3	position;
	Quat	previousRotation;
	Quat	rotation;
	Vec3	squashNormal;
	float	squash;
	float	squashAge;
};


}	// namespace


struct World::Private {
	Private(int32 maxPebbles)
		:
		maxPebbles(maxPebbles),
		temp(4 * 1024 * 1024),
		jobs(cMaxPhysicsJobs),
		pairs(kLayerCount),
		broad(kLayerCount, 2),
		nextSerial(1),
		accumulator(0),
		alpha(1),
		handle(),
		heldSerial(0),
		random((uint32)system_time()),
		radius(0),
		ready(false)
	{
		room.left = -5;
		room.right = 5;
		room.top = 6;
		room.depth = 1.4f;
	}

	int32						maxPebbles;
	TempAllocatorImpl			temp;
	// One thread: a few dozen bodies are quicker without a pool, and the
	// render thread keeps the other cores for drawing.
	JobSystemSingleThreaded		jobs;
	ObjectLayerPairFilterTable	pairs;
	BroadPhaseLayerInterfaceTable broad;
	// Made once the two tables above are filled; it reads them. Declared
	// before physics, so it outlives it.
	std::unique_ptr<ObjectVsBroadPhaseLayerFilterTable> objectVsBroad;
	PhysicsSystem				physics;
	SquashListener				listener;
	RefConst<Shape>				stone;
	RefConst<Shape>				handleShape;
	BodyID						walls[6];
	std::vector<Pebble>			pebbles;	// the oldest first
	uint64						nextSerial;
	float						accumulator;
	float						alpha;
	Room						room;

	// The pebble being carried.
	BodyID						handle;
	Ref<Constraint>				joint;
	uint64						heldSerial;
	Vec3						grabPoint;
	Vec3						grabFacing;
	Vec3						grabTarget;

	std::mt19937				random;
	float						radius;
	bool						ready;

	float Random(float low, float high)
	{
		return std::uniform_real_distribution<float>(low, high)(random);
	}

	BodyInterface& Bodies() { return physics.GetBodyInterface(); }

	Pebble* Find(uint64 serial)
	{
		for (Pebble& pebble : pebbles) {
			if (pebble.serial == serial)
				return &pebble;
		}
		return NULL;
	}

	void PlaceWalls();
	void Remove(size_t index);
	void ReleaseHandle();
	void KeepMoving(float dt);
	void KeepInside();
	void Step();
	Vec3 Clamp(Vec3 where) const;
};


// #pragma mark - the stone


// The physics shape: the convex hull of the stone. It fills the hole, which
// only matters if another pebble could pass through it; none can. In each of
// 24 directions and 5 height bands, the vertex farthest from the centre
// gives a point, so the hull follows the rounded edge of the real mesh.
static RefConst<Shape>
make_stone_shape(float& radius)
{
	const int kSectors = 24;
	const int kBands = 5;
	const float kBandTop[kBands] = {0.2f, 0.5f, 0.8f, 0.95f, 1.01f};
	float halfThickness = 0;
	for (int32 i = 0; i < kR5Pebble3DFrontVertexCount; i++) {
		if (kR5Pebble3DFrontVertices[i][2] > halfThickness)
			halfThickness = kR5Pebble3DFrontVertices[i][2];
	}

	float best[kSectors][kBands];
	int32 bestIndex[kSectors][kBands];
	for (int s = 0; s < kSectors; s++) {
		for (int b = 0; b < kBands; b++) {
			best[s][b] = -1;
			bestIndex[s][b] = -1;
		}
	}
	double outer = 0;
	int32 outerCount = 0;
	for (int32 i = 0; i < kR5Pebble3DFrontVertexCount; i++) {
		float x = kR5Pebble3DFrontVertices[i][0] - 50.0f;
		float y = 50.0f - kR5Pebble3DFrontVertices[i][1];
		float h = kR5Pebble3DFrontVertices[i][2];
		float distance = sqrtf(x * x + y * y);
		// Rim vertices far from the centre lie on the outline, not on the
		// edge of the hole: their mean distance is the radius.
		if (i < kR5Pebble3DRim && distance > 34.0f) {
			outer += distance;
			outerCount++;
		}
		float angle = atan2f(y, x) + (float)M_PI;
		int sector = (int)(angle / (2 * (float)M_PI) * kSectors) % kSectors;
		int band = 0;
		while (band < kBands - 1 && h > kBandTop[band] * halfThickness)
			band++;
		if (distance > best[sector][band]) {
			best[sector][band] = distance;
			bestIndex[sector][band] = i;
		}
	}
	radius = outerCount > 0 ? (float)(outer / outerCount) * kScale : 0.88f;

	Array<Vec3> points;
	for (int s = 0; s < kSectors; s++) {
		for (int b = 0; b < kBands; b++) {
			int32 i = bestIndex[s][b];
			if (i < 0)
				continue;
			float x = (kR5Pebble3DFrontVertices[i][0] - 50.0f) * kScale;
			float y = (50.0f - kR5Pebble3DFrontVertices[i][1]) * kScale;
			float h = kR5Pebble3DFrontVertices[i][2] * kScale;
			points.push_back(Vec3(x, y, h));
			if (h > 0)
				points.push_back(Vec3(x, y, -h));
		}
	}
	ConvexHullShapeSettings settings(points, 0.02f);
	ShapeSettings::ShapeResult result = settings.Create();
	if (result.HasError())
		return NULL;
	return result.Get();
}


// #pragma mark - World


World::World(int32 maxPebbles)
	:
	fPrivate(NULL)
{
	RegisterDefaultAllocator();
	Factory::sInstance = new Factory();
	RegisterTypes();

	fPrivate = new Private(maxPebbles);
	Private& d = *fPrivate;
	d.pairs.EnableCollision(kLayerPebble, kLayerWall);
	d.pairs.EnableCollision(kLayerPebble, kLayerPebble);
	d.broad.MapObjectToBroadPhaseLayer(kLayerWall, BroadPhaseLayer(0));
	d.broad.MapObjectToBroadPhaseLayer(kLayerPebble, BroadPhaseLayer(1));
	d.broad.MapObjectToBroadPhaseLayer(kLayerHandle, BroadPhaseLayer(1));
	d.objectVsBroad.reset(new ObjectVsBroadPhaseLayerFilterTable(d.broad, 2,
		d.pairs, kLayerCount));
	d.physics.Init(128, 0, 2048, 2048, d.broad, *d.objectVsBroad, d.pairs);
	d.physics.SetGravity(Vec3::sZero());
	d.physics.SetContactListener(&d.listener);

	d.stone = make_stone_shape(d.radius);
	d.handleShape = new SphereShape(0.02f);
	if (d.stone == NULL)
		return;

	const Vec3 halves[6] = {
		Vec3(kWallHalf, kWallReach, kWallReach),	// left
		Vec3(kWallHalf, kWallReach, kWallReach),	// right
		Vec3(kWallReach, kWallHalf, kWallReach),	// floor
		Vec3(kWallReach, kWallHalf, kWallReach),	// top
		Vec3(kWallReach, kWallReach, kWallHalf),	// back
		Vec3(kWallReach, kWallReach, kWallHalf)		// front
	};
	for (int i = 0; i < 6; i++) {
		BodyCreationSettings wall(new BoxShape(halves[i]), RVec3::sZero(),
			Quat::sIdentity(), EMotionType::Static, kLayerWall);
		wall.mRestitution = 0.9f;
		wall.mFriction = 0.08f;
		d.walls[i] = d.Bodies().CreateAndAddBody(wall, EActivation::DontActivate);
	}
	d.PlaceWalls();
	d.ready = true;
}


World::~World()
{
	if (fPrivate != NULL) {
		Private& d = *fPrivate;
		d.ReleaseHandle();
		while (!d.pebbles.empty())
			d.Remove(0);
		for (int i = 0; i < 6; i++) {
			if (!d.walls[i].IsInvalid()) {
				d.Bodies().RemoveBody(d.walls[i]);
				d.Bodies().DestroyBody(d.walls[i]);
			}
		}
		delete fPrivate;
	}
	UnregisterTypes();
	delete Factory::sInstance;
	Factory::sInstance = NULL;
}


status_t
World::InitCheck() const
{
	return fPrivate != NULL && fPrivate->ready ? B_OK : B_ERROR;
}


float
World::Scale() const
{
	return kScale;
}


float
World::Radius() const
{
	return fPrivate->radius;
}


void
World::SetRoom(const Room& room)
{
	fPrivate->room = room;
	fPrivate->PlaceWalls();
	fPrivate->KeepInside();
}


void
World::Private::PlaceWalls()
{
	const RVec3 places[6] = {
		RVec3(room.left - kWallHalf, 0, 0),
		RVec3(room.right + kWallHalf, 0, 0),
		RVec3(0, -kWallHalf, 0),
		RVec3(0, room.top + kWallHalf, 0),
		RVec3(0, 0, -room.depth - kWallHalf),
		RVec3(0, 0, room.depth + kWallHalf)
	};
	for (int i = 0; i < 6; i++) {
		if (!walls[i].IsInvalid())
			Bodies().SetPosition(walls[i], places[i], EActivation::DontActivate);
	}
}


Vec3
World::Private::Clamp(Vec3 where) const
{
	float margin = radius;
	float x = std::min(room.right - margin, std::max(room.left + margin, where.GetX()));
	float y = std::min(room.top - margin, std::max(margin, where.GetY()));
	float zMargin = std::min(margin, room.depth * 0.9f);
	float z = std::min(room.depth - zMargin, std::max(-room.depth + zMargin, where.GetZ()));
	return Vec3(x, y, z);
}


// After a resize, or after a very fast throw: a pebble outside the box is
// put back in, and keeps going inward.
void
World::Private::KeepInside()
{
	for (Pebble& pebble : pebbles) {
		RVec3 position;
		Quat rotation;
		Bodies().GetPositionAndRotation(pebble.body, position, rotation);
		Vec3 inside = Clamp(Vec3(position));
		Vec3 away = Vec3(position) - inside;
		if (away.LengthSq() < 0.25f * radius * radius)
			continue;
		Bodies().SetPosition(pebble.body, RVec3(inside), EActivation::Activate);
		Vec3 velocity = Bodies().GetLinearVelocity(pebble.body);
		if (velocity.Dot(away) > 0)
			velocity -= 2 * velocity.Dot(away.Normalized()) * away.Normalized();
		Bodies().SetLinearVelocity(pebble.body, velocity);
		pebble.position = pebble.previousPosition = inside;
	}
}


void
World::StartOver()
{
	Private& d = *fPrivate;
	d.ReleaseHandle();
	while (!d.pebbles.empty())
		d.Remove(0);
	const Room& room = d.room;
	for (int k = 0; k < 3; k++) {
		AddPebble(make3(room.left + (room.right - room.left) * (0.2f + 0.3f * k),
			room.top * (0.3f + 0.2f * k), 0));
	}
}


void
World::AddPebble(Point3 where)
{
	Private& d = *fPrivate;
	if ((int32)d.pebbles.size() >= d.maxPebbles)
		d.Remove(0);

	Vec3 position = d.Clamp(Vec3(where.x, where.y, where.z));
	Quat rotation = Quat::sEulerAngles(Vec3(d.Random(0, 6.28f),
		d.Random(0, 6.28f), 0));
	BodyCreationSettings settings(d.stone, RVec3(position), rotation,
		EMotionType::Dynamic, kLayerPebble);
	// Lively: bouncy and slippery, little damping.
	settings.mRestitution = 0.88f;
	settings.mFriction = 0.08f;
	settings.mLinearDamping = 0.004f;
	settings.mAngularDamping = 0.01f;
	settings.mAllowSleeping = false;
	settings.mMotionQuality = EMotionQuality::LinearCast;
	settings.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
	settings.mMassPropertiesOverride.mMass = 1.0f;
	// Drift off in a random direction, mostly in the picture's plane.
	float heading = d.Random(0, 2 * (float)M_PI);
	settings.mLinearVelocity = Vec3(cosf(heading) * 3, sinf(heading) * 3,
		d.Random(-0.4f, 0.4f));
	settings.mAngularVelocity = Vec3(d.Random(-3, 3), d.Random(-3, 3),
		d.Random(-3, 3));
	uint64 serial = d.nextSerial++;
	settings.mUserData = serial;

	Pebble pebble;
	pebble.body = d.Bodies().CreateAndAddBody(settings, EActivation::Activate);
	if (pebble.body.IsInvalid())
		return;
	pebble.serial = serial;
	pebble.position = pebble.previousPosition = position;
	pebble.rotation = pebble.previousRotation = rotation;
	pebble.squashNormal = Vec3(0, 1, 0);
	pebble.squash = 0;
	pebble.squashAge = 9;
	d.pebbles.push_back(pebble);
}


void
World::AddRandomPebble()
{
	const Room& room = fPrivate->room;
	AddPebble(make3(fPrivate->Random(room.left, room.right),
		fPrivate->Random(0, room.top), 0));
}


void
World::Private::Remove(size_t index)
{
	Pebble& pebble = pebbles[index];
	if (joint != NULL && pebble.serial == heldSerial)
		ReleaseHandle();
	Bodies().RemoveBody(pebble.body);
	Bodies().DestroyBody(pebble.body);
	pebbles.erase(pebbles.begin() + index);
}


bool
World::Grab(Point3 origin, Point3 direction, Point3 facing)
{
	Private& d = *fPrivate;
	d.ReleaseHandle();
	Vec3 start(origin.x, origin.y, origin.z);
	Vec3 along = Vec3(direction.x, direction.y, direction.z) * 100.0f;
	RRayCast ray(RVec3(start), along);
	RayCastResult hit;
	SpecifiedObjectLayerFilter onlyPebbles(kLayerPebble);
	if (!d.physics.GetNarrowPhaseQuery().CastRay(ray, hit, {}, onlyPebbles))
		return false;
	uint64 serial = d.Bodies().GetUserData(hit.mBodyID);
	if (d.Find(serial) == NULL)
		return false;

	Vec3 point = start + along * hit.mFraction;
	BodyCreationSettings settings(d.handleShape, RVec3(point), Quat::sIdentity(),
		EMotionType::Kinematic, kLayerHandle);
	settings.mAllowSleeping = false;
	d.handle = d.Bodies().CreateAndAddBody(settings, EActivation::Activate);
	if (d.handle.IsInvalid())
		return false;
	PointConstraintSettings joint;
	joint.mSpace = EConstraintSpace::WorldSpace;
	joint.mPoint1 = RVec3(point);
	joint.mPoint2 = RVec3(point);
	d.joint = d.Bodies().CreateConstraint(&joint, hit.mBodyID, d.handle);
	if (d.joint == NULL) {
		d.ReleaseHandle();
		return false;
	}
	d.physics.AddConstraint(d.joint);
	d.heldSerial = serial;
	d.grabPoint = point;
	d.grabFacing = Vec3(facing.x, facing.y, facing.z).Normalized();
	d.grabTarget = point;
	return true;
}


void
World::MoveGrab(Point3 origin, Point3 direction)
{
	Private& d = *fPrivate;
	if (d.joint == NULL)
		return;
	Vec3 start(origin.x, origin.y, origin.z);
	Vec3 along(direction.x, direction.y, direction.z);
	float facing = along.Dot(d.grabFacing);
	if (fabsf(facing) < 1e-4f)
		return;
	float t = (d.grabPoint - start).Dot(d.grabFacing) / facing;
	if (t <= 0)
		return;
	// The grab point may come near a wall, but the pebble stays in.
	d.grabTarget = d.Clamp(start + along * t);
}


void
World::Release(bool click)
{
	Private& d = *fPrivate;
	if (d.joint == NULL)
		return;
	uint64 serial = d.heldSerial;
	// Let go: the pebble keeps the speed and spin the drag gave it.
	d.ReleaseHandle();
	Pebble* pebble = d.Find(serial);
	if (click && pebble != NULL) {
		// A click on a pebble: a push with a spin.
		d.Bodies().AddImpulse(pebble->body, Vec3(0, 6, 0));
		d.Bodies().SetAngularVelocity(pebble->body, Vec3(d.Random(-7, 7),
			d.Random(-7, 7), 0));
	}
}


bool
World::IsHolding() const
{
	return fPrivate->joint != NULL;
}


void
World::Private::ReleaseHandle()
{
	if (joint != NULL) {
		physics.RemoveConstraint(joint);
		joint = NULL;
	}
	if (!handle.IsInvalid()) {
		Bodies().RemoveBody(handle);
		Bodies().DestroyBody(handle);
		handle = BodyID();
	}
	heldSerial = 0;
}


Point3
World::PointInRoom(Point3 origin, Point3 direction) const
{
	Vec3 start(origin.x, origin.y, origin.z);
	Vec3 along(direction.x, direction.y, direction.z);
	Vec3 point = start;
	if (fabsf(along.GetZ()) > 1e-4f)
		point = start + along * (-start.GetZ() / along.GetZ());
	Vec3 inside = fPrivate->Clamp(point);
	return make3(inside.GetX(), inside.GetY(), 0);
}


// In space (owner, 13 Dec 2026): bounces lose a little energy, so a pebble
// that got slower than its cruising speed is brought back up to it, gently,
// in the direction it already goes. Not while held.
void
World::Private::KeepMoving(float dt)
{
	for (Pebble& pebble : pebbles) {
		if (joint != NULL && pebble.serial == heldSerial)
			continue;
		Vec3 velocity = Bodies().GetLinearVelocity(pebble.body);
		float speed = velocity.Length();
		if (speed < 0.05f) {
			velocity = Vec3(Random(-0.5f, 0.5f), Random(-0.5f, 0.5f),
				Random(-0.15f, 0.15f));
		} else if (speed < kCruise)
			velocity *= 1 + std::min(1.0f, dt * 1.5f) * (kCruise / speed - 1);
		Bodies().SetLinearVelocity(pebble.body, velocity);

		Vec3 spin = Bodies().GetAngularVelocity(pebble.body);
		float turning = spin.Length();
		if (turning < 0.05f)
			spin = Vec3(Random(-0.5f, 0.5f), Random(-0.5f, 0.5f), Random(-0.5f, 0.5f));
		else if (turning < kSpin)
			spin *= 1 + std::min(1.0f, dt) * (kSpin / turning - 1);
		Bodies().SetAngularVelocity(pebble.body, spin);
	}
}


void
World::Private::Step()
{
	KeepMoving(kStep);
	if (!handle.IsInvalid())
		Bodies().MoveKinematic(handle, RVec3(grabTarget), Quat::sIdentity(), kStep);
	for (Pebble& pebble : pebbles) {
		pebble.previousPosition = pebble.position;
		pebble.previousRotation = pebble.rotation;
	}
	physics.Update(kStep, 1, &temp, &jobs);
	for (Pebble& pebble : pebbles) {
		RVec3 position;
		Bodies().GetPositionAndRotation(pebble.body, position, pebble.rotation);
		pebble.position = Vec3(position);
	}

	std::vector<Hit> hits;
	listener.Take(hits);
	for (const Hit& hit : hits) {
		Pebble* pebble = Find(hit.serial);
		if (pebble == NULL)
			continue;
		pebble->squashNormal = hit.normal.Normalized();
		pebble->squash = std::min(0.22f, hit.speed * 0.018f);
		pebble->squashAge = 0;
	}
}


void
World::Advance(float seconds)
{
	Private& d = *fPrivate;
	if (seconds < 0)
		seconds = 0;
	if (seconds > kMaxFrame)
		seconds = kMaxFrame;
	d.accumulator += seconds;
	int steps = 0;
	while (d.accumulator >= kStep) {
		d.Step();
		d.accumulator -= kStep;
		steps++;
	}
	if (steps > 0)
		d.KeepInside();
	d.alpha = d.accumulator / kStep;
	for (Pebble& pebble : d.pebbles)
		pebble.squashAge += seconds;
}


int32
World::Draw(PebbleDraw* out, int32 maximum) const
{
	const Private& d = *fPrivate;
	int32 count = 0;
	for (const Pebble& pebble : d.pebbles) {
		if (count >= maximum)
			break;
		Vec3 position = pebble.previousPosition
			+ (pebble.position - pebble.previousPosition) * d.alpha;
		Quat rotation = pebble.previousRotation.SLERP(pebble.rotation, d.alpha)
			.Normalized();
		Mat44 turn = Mat44::sRotation(rotation);
		float r[3][3];	// r[column][row]
		for (int c = 0; c < 3; c++) {
			Vec3 axis = turn.GetColumn3(c);
			r[c][0] = axis.GetX();
			r[c][1] = axis.GetY();
			r[c][2] = axis.GetZ();
		}

		// Squash and stretch along the contact normal, keeping the volume,
		// then a damped wobble back. Only the picture squashes.
		float age = pebble.squashAge;
		float amount = pebble.squash * expf(-age * 10) * cosf(age * 34);
		float k = 1 - amount;
		float a = 1 / sqrtf(k);
		float n[3] = {pebble.squashNormal.GetX(), pebble.squashNormal.GetY(),
			pebble.squashNormal.GetZ()};
		// s = a I + (k - a) n n^T, and its inverse for the normals.
		float s[3][3];
		float inverse[3][3];
		for (int i = 0; i < 3; i++) {
			for (int j = 0; j < 3; j++) {
				float identity = i == j ? 1.0f : 0.0f;
				s[i][j] = a * identity + (k - a) * n[i] * n[j];
				inverse[i][j] = identity / a + (1 / k - 1 / a) * n[i] * n[j];
			}
		}

		PebbleDraw& draw = out[count++];
		memset(&draw, 0, sizeof(draw));
		for (int c = 0; c < 3; c++) {
			for (int row = 0; row < 3; row++) {
				float model = 0;
				float normal = 0;
				for (int m = 0; m < 3; m++) {
					model += s[row][m] * r[c][m];
					normal += inverse[row][m] * r[c][m];
				}
				draw.model[c * 4 + row] = model * kScale;
				draw.normal[c * 4 + row] = normal;
			}
		}
		draw.model[12] = position.GetX();
		draw.model[13] = position.GetY();
		draw.model[14] = position.GetZ();
		draw.model[15] = 1;
		draw.center = make3(position.GetX(), position.GetY(), position.GetZ());
		draw.axisU = make3(r[0][0] * d.radius, r[0][1] * d.radius, r[0][2] * d.radius);
		draw.axisV = make3(r[1][0] * d.radius, r[1][1] * d.radius, r[1][2] * d.radius);
	}
	return count;
}
