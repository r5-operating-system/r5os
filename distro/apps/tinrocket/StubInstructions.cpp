/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the 8086 of the unpacking stub: the instructions, one group
 * each. Anything a stub has no use for (ports, multiplying, interrupts other
 * than two DOS calls) ends the run.
 */


#include "StubMachine.h"


namespace TinRocket {


bool
StubMachine::_Step()
{
	fOverride = -1;
	fRepeat = 0;
	uint8_t code = _Fetch8();
	for (int32_t prefixes = 0; prefixes < 4; prefixes++) {
		if ((code & 0xE7) == 0x26)
			fOverride = (code >> 3) & 3;
		else if (code == 0xF2 || code == 0xF3)
			fRepeat = code;
		else
			break;
		code = _Fetch8();
	}

	if (code < 0x40)
		return (code & 7) < 6 ? _StepArithmetic(code) : _StepStack(code);
	if (code < 0x50)
		return _StepRegisters(code);
	if (code < 0x60)
		return _StepStack(code);
	if (code >= 0x70 && code < 0x80)
		return _StepJump(code);
	if (code >= 0x80 && code < 0x84)
		return _StepArithmetic(code);
	if (code == 0x8F || code == 0x9C || code == 0x9D)
		return _StepStack(code);
	if (code == 0x90)
		return true;
	if (code >= 0x91 && code < 0x98)
		return _StepRegisters(code);
	if (code == 0x9A)
		return _StepJump(code);
	if (code >= 0x84 && code < 0x8F)
		return _StepMove(code);
	if ((code >= 0xA0 && code < 0xA4) || code == 0xA8 || code == 0xA9)
		return _StepMove(code);
	if (code >= 0xA4 && code < 0xB0)
		return _StepString(code);
	if (code >= 0xB0 && code < 0xC0)
		return _StepMove(code);
	if (code >= 0xC4 && code < 0xC8)
		return _StepMove(code);
	if (code >= 0xD0 && code < 0xD4)
		return _StepUnary(code);
	if (code == 0xF6 || code == 0xF7)
		return _StepUnary(code);
	if (code == 0xFE || code == 0xFF)
		return _StepIndirect(code);
	if (code >= 0xF5)
		return _StepFlags(code);
	return _StepJump(code);
}


bool
StubMachine::_StepArithmetic(uint8_t code)
{
	bool wide = (code & 1) != 0;
	if (code >= 0x80) {
		// A number in the program: 0x83 has a byte that keeps its sign.
		Operand operand = _FetchOperand();
		uint32_t a = _Load(operand, wide);
		uint32_t b = code == 0x83 ? (uint16_t)(int16_t)(int8_t)_Fetch8()
			: _Fetch(wide);
		uint32_t result = _Calculate((Operation)operand.reg, a, b, wide);
		if (operand.reg != kCompare)
			_Store(operand, wide, result);
		return true;
	}

	Operation operation = (Operation)(code >> 3);
	uint32_t result;
	if ((code & 4) != 0) {
		result = _Calculate(operation, _Register(kAX, wide), _Fetch(wide),
			wide);
		if (operation != kCompare)
			_SetRegister(kAX, wide, result);
		return true;
	}

	Operand operand = _FetchOperand();
	bool toRegister = (code & 2) != 0;
	uint32_t inRegister = _Register(operand.reg, wide);
	uint32_t other = _Load(operand, wide);
	result = toRegister ? _Calculate(operation, inRegister, other, wide)
		: _Calculate(operation, other, inRegister, wide);
	if (operation == kCompare)
		return true;
	if (toRegister)
		_SetRegister(operand.reg, wide, result);
	else
		_Store(operand, wide, result);
	return true;
}


bool
StubMachine::_StepRegisters(uint8_t code)
{
	uint8_t index = code & 7;
	if (code >= 0x91) {
		uint16_t value = fRegisters[index];
		fRegisters[index] = fRegisters[kAX];
		fRegisters[kAX] = value;
		return true;
	}
	// One more or one less; the carry stays as it was.
	bool carry = fCarry;
	fRegisters[index] = (uint16_t)_Calculate(code < 0x48 ? kAdd : kSub,
		fRegisters[index], 1, true);
	fCarry = carry;
	return true;
}


bool
StubMachine::_StepMove(uint8_t code)
{
	bool wide = (code & 1) != 0;
	if (code >= 0xB0 && code < 0xC0) {
		wide = code >= 0xB8;
		_SetRegister(code & 7, wide, _Fetch(wide));
		return true;
	}
	if (code == 0xA8 || code == 0xA9) {
		_Calculate(kAnd, _Register(kAX, wide), _Fetch(wide), wide);
		return true;
	}
	if (code >= 0xA0 && code < 0xA4) {
		uint16_t offset = _Fetch16();
		uint32_t address = Address(fSegments[fOverride >= 0 ? fOverride : kDS],
			offset);
		if (code < 0xA2)
			_SetRegister(kAX, wide, _Read(address, wide));
		else
			_Write(address, wide, _Register(kAX, wide));
		return true;
	}

	Operand operand = _FetchOperand();
	switch (code) {
		case 0x84:
		case 0x85:
			_Calculate(kAnd, _Load(operand, wide),
				_Register(operand.reg, wide), wide);
			return true;
		case 0x86:
		case 0x87:
		{
			uint32_t value = _Load(operand, wide);
			_Store(operand, wide, _Register(operand.reg, wide));
			_SetRegister(operand.reg, wide, value);
			return true;
		}
		case 0x88:
		case 0x89:
			_Store(operand, wide, _Register(operand.reg, wide));
			return true;
		case 0x8A:
		case 0x8B:
			_SetRegister(operand.reg, wide, _Load(operand, wide));
			return true;
		case 0x8C:
			_Store(operand, true, fSegments[operand.reg & 3]);
			return true;
		case 0x8D:
			fRegisters[operand.reg] = operand.offset;
			return !operand.isRegister;
		case 0x8E:
			if ((operand.reg & 3) == kCS)
				return false;
			fSegments[operand.reg & 3] = (uint16_t)_Load(operand, true);
			return true;
		case 0xC4:
		case 0xC5:
			fRegisters[operand.reg] = _Read16(operand.address);
			fSegments[code == 0xC4 ? kES : kDS]
				= _Read16(operand.address + 2);
			return !operand.isRegister;
		default:
			_Store(operand, wide, _Fetch(wide));
			return true;
	}
}


bool
StubMachine::_StepStack(uint8_t code)
{
	if (code < 0x20) {
		int32_t segment = code >> 3;
		if ((code & 7) == 6)
			_Push(fSegments[segment]);
		else if (segment != kCS)
			fSegments[segment] = _Pop();
		else
			return false;
		return true;
	}
	if (code >= 0x50 && code < 0x58) {
		_Push(fRegisters[code & 7]);
		return true;
	}
	if (code >= 0x58 && code < 0x60) {
		fRegisters[code & 7] = _Pop();
		return true;
	}
	if (code == 0x8F) {
		Operand operand = _FetchOperand();
		_Store(operand, true, _Pop());
		return true;
	}
	if (code == 0x9C) {
		_Push(_Flags());
		return true;
	}
	if (code == 0x9D) {
		_SetFlags(_Pop());
		return true;
	}
	return false;
}


bool
StubMachine::_StepJump(uint8_t code)
{
	if ((code >= 0x70 && code < 0x80) || (code >= 0xE0 && code < 0xE4)
		|| code == 0xEB) {
		int8_t distance = (int8_t)_Fetch8();
		bool jump = true;
		if (code < 0x80)
			jump = _Condition(code & 15);
		else if (code == 0xE3)
			jump = fRegisters[kCX] == 0;
		else if (code != 0xEB) {
			jump = --fRegisters[kCX] != 0;
			if (code != 0xE2)
				jump = jump && fZero == (code == 0xE1);
		}
		if (jump)
			fIP = (uint16_t)(fIP + distance);
		return true;
	}

	uint16_t offset;
	uint16_t segment;
	switch (code) {
		case 0xE8:
		case 0xE9:
			offset = _Fetch16();
			if (code == 0xE8)
				_Push(fIP);
			fIP = (uint16_t)(fIP + offset);
			return true;
		case 0xC2:
		case 0xC3:
			offset = code == 0xC2 ? _Fetch16() : 0;
			fIP = _Pop();
			fRegisters[kSP] = (uint16_t)(fRegisters[kSP] + offset);
			return true;
		case 0x9A:
		case 0xEA:
			offset = _Fetch16();
			segment = _Fetch16();
			if (code == 0x9A) {
				_Push(fSegments[kCS]);
				_Push(fIP);
			}
			_FarJump(segment, offset);
			return true;
		case 0xCB:
			offset = _Pop();
			segment = _Pop();
			_FarJump(segment, offset);
			return true;
		case 0xCD:
			// DOS: which version, and make my memory block another size. A
			// stub asks no more.
			if (_Fetch8() != 0x21)
				return false;
			if (_Register(4, false) == 0x30) {
				fRegisters[kAX] = 5;
				return true;
			}
			fCarry = false;
			return _Register(4, false) == 0x4A;
		default:
			return false;
	}
}


bool
StubMachine::_StepFlags(uint8_t code)
{
	switch (code) {
		case 0xF5:
			fCarry = !fCarry;
			return true;
		case 0xF8:
		case 0xF9:
			fCarry = code == 0xF9;
			return true;
		case 0xFA:
		case 0xFB:
			// Interrupts off and on: there are none.
			return true;
		case 0xFC:
		case 0xFD:
			fDown = code == 0xFD;
			return true;
		default:
			return false;
	}
}


bool
StubMachine::_StepString(uint8_t code)
{
	bool wide = (code & 1) != 0;
	uint16_t step = (uint16_t)((fDown ? -1 : 1) * (wide ? 2 : 1));
	uint8_t kind = code & 0xFE;
	bool readsSource = kind == 0xA4 || kind == 0xA6 || kind == 0xAC;
	bool usesTarget = kind != 0xAC;
	bool compares = kind == 0xA6 || kind == 0xAE;
	uint16_t source = fSegments[fOverride >= 0 ? fOverride : kDS];
	while (fRepeat == 0 || fRegisters[kCX] != 0) {
		if (fStepsLeft == 0)
			return false;
		uint32_t to = Address(fSegments[kES], fRegisters[kDI]);
		uint32_t value = readsSource
			? _Read(Address(source, fRegisters[kSI]), wide)
			: _Register(kAX, wide);
		if (compares)
			_Calculate(kCompare, value, _Read(to, wide), wide);
		else if (kind == 0xAC)
			_SetRegister(kAX, wide, value);
		else
			_Write(to, wide, value);
		if (readsSource)
			fRegisters[kSI] = (uint16_t)(fRegisters[kSI] + step);
		if (usesTarget)
			fRegisters[kDI] = (uint16_t)(fRegisters[kDI] + step);
		if (fRepeat == 0)
			break;
		fStepsLeft--;
		fRegisters[kCX]--;
		if (compares && fZero != (fRepeat == 0xF3))
			break;
	}
	return true;
}


bool
StubMachine::_StepUnary(uint8_t code)
{
	bool wide = (code & 1) != 0;
	Operand operand = _FetchOperand();
	uint32_t value = _Load(operand, wide);
	if (code < 0xE0) {
		uint32_t count = code < 0xD2 ? 1 : _Register(kCX, false);
		_Store(operand, wide, _Shift(operand.reg, value, count, wide));
		return true;
	}
	switch (operand.reg) {
		case 0:
			_Calculate(kAnd, value, _Fetch(wide), wide);
			return true;
		case 2:
			_Store(operand, wide, ~value);
			return true;
		case 3:
			_Store(operand, wide, _Calculate(kSub, 0, value, wide));
			return true;
		default:
			return false;
	}
}


bool
StubMachine::_StepIndirect(uint8_t code)
{
	bool wide = (code & 1) != 0;
	Operand operand = _FetchOperand();
	uint16_t value = (uint16_t)_Load(operand, wide);
	if (operand.reg < 2) {
		bool carry = fCarry;
		_Store(operand, wide,
			_Calculate(operand.reg == 0 ? kAdd : kSub, value, 1, wide));
		fCarry = carry;
		return true;
	}
	if (!wide)
		return false;
	switch (operand.reg) {
		case 2:
			_Push(fIP);
			fIP = value;
			return true;
		case 4:
			fIP = value;
			return true;
		case 5:
			if (operand.isRegister)
				return false;
			_FarJump(_Read16(operand.address + 2), value);
			return true;
		case 6:
			_Push(value);
			return true;
		default:
			return false;
	}
}


}	// namespace TinRocket
