/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: a small 8086, just large enough to run the unpacking stub at
 * the start of a PKLITE program. The game's program is packed that way, and
 * the stub is what unpacks it. It runs in a megabyte of its own: it cannot
 * reach files, the system or this program's memory, and it stops after a
 * fixed number of steps.
 */
#ifndef STUB_MACHINE_H
#define STUB_MACHINE_H


#include "ByteReader.h"


namespace TinRocket {


class StubMachine {
public:
	enum {
		kMemorySize		= 0x100000,
		kLoadSegment	= 0x1010
			// where the program is put, after a DOS program prefix
	};

	enum Register {
		kAX, kCX, kDX, kBX, kSP, kBP, kSI, kDI
	};
	enum Segment {
		kES, kCS, kSS, kDS
	};

								StubMachine();

			ByteVector&			Memory() { return fMemory; }
			void				SetRegister(Register index, uint16_t value)
									{ fRegisters[index] = value; }
			void				SetSegment(Segment index, uint16_t value)
									{ fSegments[index] = value; }
			void				SetStart(uint16_t offset) { fIP = offset; }

			// Runs until the stub jumps back down into the program it has
			// unpacked. False when it does something a stub does not do.
			bool				Run();

	static	uint32_t			Address(uint16_t segment, uint16_t offset)
									{ return (((uint32_t)segment << 4)
										+ offset) & (kMemorySize - 1); }

private:
	struct Operand {
			bool				isRegister;
			uint8_t				reg;
				// the middle field: a register, or which operation
			uint8_t				rm;
			uint16_t			offset;
			uint32_t			address;
	};

	enum Operation {
		kAdd, kOr, kAddCarry, kSubBorrow, kAnd, kSub, kXor, kCompare
	};

			uint8_t				_Read8(uint32_t address) const;
			uint16_t			_Read16(uint32_t address) const;
			uint32_t			_Read(uint32_t address, bool wide) const;
			void				_Write(uint32_t address, bool wide,
									uint32_t value);
			uint8_t				_Fetch8();
			uint16_t			_Fetch16();
			uint32_t			_Fetch(bool wide);

			uint32_t			_Register(uint8_t index, bool wide) const;
			void				_SetRegister(uint8_t index, bool wide,
									uint32_t value);
			Operand				_FetchOperand();
			uint32_t			_Load(const Operand& operand, bool wide) const;
			void				_Store(const Operand& operand, bool wide,
									uint32_t value);
			void				_Push(uint16_t value);
			uint16_t			_Pop();
			void				_FarJump(uint16_t segment, uint16_t offset);

			void				_SetResult(uint32_t value, bool wide);
			uint32_t			_Calculate(Operation operation, uint32_t a,
									uint32_t b, bool wide);
			uint32_t			_Shift(uint8_t operation, uint32_t value,
									uint32_t count, bool wide);
			bool				_Condition(uint8_t code) const;
			uint16_t			_Flags() const;
			void				_SetFlags(uint16_t flags);

			bool				_Step();
			bool				_StepArithmetic(uint8_t code);
			bool				_StepRegisters(uint8_t code);
			bool				_StepMove(uint8_t code);
			bool				_StepStack(uint8_t code);
			bool				_StepJump(uint8_t code);
			bool				_StepFlags(uint8_t code);
			bool				_StepString(uint8_t code);
			bool				_StepUnary(uint8_t code);
			bool				_StepIndirect(uint8_t code);

			ByteVector			fMemory;
			uint16_t			fRegisters[8];
			uint16_t			fSegments[4];
			uint16_t			fIP;

			bool				fCarry;
			bool				fZero;
			bool				fSign;
			bool				fOverflow;
			bool				fDown;
				// string instructions go to lower addresses
			uint8_t				fParityByte;

			int32_t				fOverride;
				// the segment a prefix chose, or -1
			uint8_t				fRepeat;

			uint32_t			fStepsLeft;
			uint32_t			fStubAddress;
				// where the stub started
			uint32_t			fMovedAddress;
				// where it moved itself to, 0 before
			bool				fDone;
};


}	// namespace TinRocket


#endif	// STUB_MACHINE_H
