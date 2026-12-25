/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the 8086 of the unpacking stub: memory, registers, flags and
 * arithmetic. The instructions are in StubInstructions.cpp.
 */


#include "StubMachine.h"

#include <string.h>


namespace TinRocket {


static const uint32_t kMaxSteps = 4 * 1000 * 1000;
	// the real stub needs less than a million; the copies of a repeated string
	// instruction count one by one


StubMachine::StubMachine()
	:
	fMemory(kMemorySize, 0),
	fIP(0),
	fCarry(false),
	fZero(false),
	fSign(false),
	fOverflow(false),
	fDown(false),
	fParityByte(0),
	fOverride(-1),
	fRepeat(0),
	fStepsLeft(kMaxSteps),
	fStubAddress(0),
	fMovedAddress(0),
	fDone(false)
{
	memset(fRegisters, 0, sizeof(fRegisters));
	memset(fSegments, 0, sizeof(fSegments));
}


bool
StubMachine::Run()
{
	fStubAddress = Address(fSegments[kCS], fIP);
	while (!fDone) {
		if (fStepsLeft == 0)
			return false;
		fStepsLeft--;
		if (!_Step())
			return false;
	}
	return true;
}


// #pragma mark - memory


uint8_t
StubMachine::_Read8(uint32_t address) const
{
	return fMemory[address & (kMemorySize - 1)];
}


uint16_t
StubMachine::_Read16(uint32_t address) const
{
	return (uint16_t)(_Read8(address) | (_Read8(address + 1) << 8));
}


uint32_t
StubMachine::_Read(uint32_t address, bool wide) const
{
	return wide ? _Read16(address) : _Read8(address);
}


void
StubMachine::_Write(uint32_t address, bool wide, uint32_t value)
{
	fMemory[address & (kMemorySize - 1)] = (uint8_t)value;
	if (wide)
		fMemory[(address + 1) & (kMemorySize - 1)] = (uint8_t)(value >> 8);
}


uint8_t
StubMachine::_Fetch8()
{
	return _Read8(Address(fSegments[kCS], fIP++));
}


uint16_t
StubMachine::_Fetch16()
{
	uint8_t low = _Fetch8();
	return (uint16_t)(low | (_Fetch8() << 8));
}


uint32_t
StubMachine::_Fetch(bool wide)
{
	return wide ? _Fetch16() : _Fetch8();
}


// #pragma mark - registers and operands


uint32_t
StubMachine::_Register(uint8_t index, bool wide) const
{
	if (wide)
		return fRegisters[index];
	// The byte registers are AL CL DL BL, then AH CH DH BH.
	uint16_t value = fRegisters[index & 3];
	return index < 4 ? value & 0xFF : value >> 8;
}


void
StubMachine::_SetRegister(uint8_t index, bool wide, uint32_t value)
{
	uint16_t& target = fRegisters[wide ? index : index & 3];
	if (wide)
		target = (uint16_t)value;
	else if (index < 4)
		target = (uint16_t)((target & 0xFF00) | (value & 0xFF));
	else
		target = (uint16_t)((target & 0x00FF) | ((value & 0xFF) << 8));
}


StubMachine::Operand
StubMachine::_FetchOperand()
{
	uint8_t byte = _Fetch8();
	uint8_t mode = byte >> 6;
	Operand operand;
	operand.reg = (byte >> 3) & 7;
	operand.rm = byte & 7;
	operand.isRegister = mode == 3;
	operand.offset = 0;
	operand.address = 0;
	if (operand.isRegister)
		return operand;

	static const int8_t kBase[8] = { kBX, kBX, kBP, kBP, -1, -1, kBP, kBX };
	static const int8_t kIndex[8] = { kSI, kDI, kSI, kDI, kSI, kDI, -1, -1 };
	int32_t segment = kDS;
	uint32_t offset = 0;
	if (mode == 0 && operand.rm == 6) {
		offset = _Fetch16();
	} else {
		if (kBase[operand.rm] >= 0)
			offset += fRegisters[kBase[operand.rm]];
		if (kIndex[operand.rm] >= 0)
			offset += fRegisters[kIndex[operand.rm]];
		if (kBase[operand.rm] == kBP)
			segment = kSS;
		if (mode == 1)
			offset += (uint32_t)(int32_t)(int8_t)_Fetch8();
		else if (mode == 2)
			offset += _Fetch16();
	}
	if (fOverride >= 0)
		segment = fOverride;
	operand.offset = (uint16_t)offset;
	operand.address = Address(fSegments[segment], operand.offset);
	return operand;
}


uint32_t
StubMachine::_Load(const Operand& operand, bool wide) const
{
	return operand.isRegister ? _Register(operand.rm, wide)
		: _Read(operand.address, wide);
}


void
StubMachine::_Store(const Operand& operand, bool wide, uint32_t value)
{
	if (operand.isRegister)
		_SetRegister(operand.rm, wide, value);
	else
		_Write(operand.address, wide, value);
}


void
StubMachine::_Push(uint16_t value)
{
	fRegisters[kSP] -= 2;
	_Write(Address(fSegments[kSS], fRegisters[kSP]), true, value);
}


uint16_t
StubMachine::_Pop()
{
	uint16_t value = _Read16(Address(fSegments[kSS], fRegisters[kSP]));
	fRegisters[kSP] += 2;
	return value;
}


void
StubMachine::_FarJump(uint16_t segment, uint16_t offset)
{
	// The stub first moves itself out of the way of what it unpacks, up in
	// memory, and jumps there. Its last jump goes back down, to the start of
	// the unpacked program.
	uint32_t address = Address(segment, offset);
	if (fMovedAddress == 0) {
		if (address >= fStubAddress)
			fMovedAddress = address;
	} else if (address < fMovedAddress)
		fDone = true;
	fSegments[kCS] = segment;
	fIP = offset;
}


// #pragma mark - arithmetic and flags


void
StubMachine::_SetResult(uint32_t value, bool wide)
{
	fZero = value == 0;
	fSign = (value & (wide ? 0x8000 : 0x80)) != 0;
	fParityByte = (uint8_t)value;
}


uint32_t
StubMachine::_Calculate(Operation operation, uint32_t a, uint32_t b, bool wide)
{
	uint32_t mask = wide ? 0xFFFF : 0xFF;
	uint32_t top = wide ? 0x8000 : 0x80;
	uint32_t result = 0;
	bool carry = false;
	bool overflow = false;
	switch (operation) {
		case kAdd:
		case kAddCarry:
			result = a + b + (operation == kAddCarry && fCarry ? 1 : 0);
			carry = result > mask;
			overflow = (~(a ^ b) & (a ^ result) & top) != 0;
			break;
		case kSub:
		case kSubBorrow:
		case kCompare:
			result = a - b - (operation == kSubBorrow && fCarry ? 1 : 0);
			carry = result > mask;
			overflow = ((a ^ b) & (a ^ result) & top) != 0;
			break;
		case kOr:
			result = a | b;
			break;
		case kAnd:
			result = a & b;
			break;
		case kXor:
			result = a ^ b;
			break;
	}
	fCarry = carry;
	fOverflow = overflow;
	result &= mask;
	_SetResult(result, wide);
	return result;
}


uint32_t
StubMachine::_Shift(uint8_t operation, uint32_t value, uint32_t count, bool wide)
{
	uint32_t mask = wide ? 0xFFFF : 0xFF;
	uint32_t top = wide ? 0x8000 : 0x80;
	for (; count > 0; count--) {
		bool left = (operation & 1) == 0;
		bool out = (value & (left ? top : 1)) != 0;
		uint32_t in = 0;
		if (operation < 2)
			in = out;
		else if (operation < 4)
			in = fCarry;
		else if (operation == 7)
			in = (value & top) != 0;
		value = left ? ((value << 1) & mask) | in
			: (value >> 1) | (in != 0 ? top : 0);
		fCarry = out;
		fOverflow = left ? ((value & top) != 0) != out
			: ((value ^ (value << 1)) & top) != 0;
		if (operation >= 4)
			_SetResult(value, wide);
	}
	return value;
}


static bool
is_even_parity(uint8_t byte)
{
	return __builtin_popcount(byte) % 2 == 0;
}


bool
StubMachine::_Condition(uint8_t code) const
{
	bool result = false;
	switch (code >> 1) {
		case 0:
			result = fOverflow;
			break;
		case 1:
			result = fCarry;
			break;
		case 2:
			result = fZero;
			break;
		case 3:
			result = fCarry || fZero;
			break;
		case 4:
			result = fSign;
			break;
		case 5:
			result = is_even_parity(fParityByte);
			break;
		case 6:
			result = fSign != fOverflow;
			break;
		case 7:
			result = fZero || fSign != fOverflow;
			break;
	}
	// The odd codes are the opposites.
	return result != ((code & 1) != 0);
}


uint16_t
StubMachine::_Flags() const
{
	return (uint16_t)(0xF002 | (fCarry ? 0x0001 : 0)
		| (is_even_parity(fParityByte) ? 0x0004 : 0) | (fZero ? 0x0040 : 0)
		| (fSign ? 0x0080 : 0) | (fDown ? 0x0400 : 0)
		| (fOverflow ? 0x0800 : 0));
}


void
StubMachine::_SetFlags(uint16_t flags)
{
	fCarry = (flags & 0x0001) != 0;
	fParityByte = (flags & 0x0004) != 0 ? 0 : 1;
	fZero = (flags & 0x0040) != 0;
	fSign = (flags & 0x0080) != 0;
	fDown = (flags & 0x0400) != 0;
	fOverflow = (flags & 0x0800) != 0;
}


}	// namespace TinRocket
