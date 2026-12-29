/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up LPS0 device for the test of S0ix in QEMU (docs/POWER.md, section
 * 6), which has none. It has the functions that a computer with an Intel
 * processor reports, and does nothing but write one letter for each call to
 * the port of QEMU's debug console: the function counted from "a" for the
 * Intel set and from "A" for that of Microsoft. A letter "?" is a call with a
 * wrong revision or a function it does not have.
 * scripts/qemu-stability-tests.py builds it with iasl and reads the letters.
 */
DefinitionBlock ("lps0.aml", "SSDT", 2, "R5OS", "R5LPS0", 0x00000001)
{
    Scope (\_SB)
    {
        Device (PEPD)
        {
            Name (_HID, "R5OS0D80")
            Name (_CID, EisaId ("PNP0D80"))

            OperationRegion (DBGP, SystemIO, 0xE9, One)
            Field (DBGP, ByteAcc, NoLock, Preserve)
            {
                DBGC,   8
            }

            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Method (_DSM, 4, Serialized)
            {
                If (LEqual (Arg0, ToUUID ("c4eb40a0-6cd2-11e2-bcfd-0800200c9a66")))
                {
                    If (LEqual (Arg2, Zero))
                    {
                        Return (Buffer (One) { 0x7F })
                    }
                    If (LOr (LNotEqual (Arg1, One), LGreater (Arg2, 6)))
                    {
                        Store (0x3F, DBGC)
                    }
                    Else
                    {
                        Add (0x61, Arg2, Local0)
                        Store (Local0, DBGC)
                    }
                }
                If (LEqual (Arg0, ToUUID ("11e00d56-ce64-47ce-837b-1f898f9aa461")))
                {
                    If (LEqual (Arg2, Zero))
                    {
                        Return (Buffer (0x02) { 0xF9, 0x01 })
                    }
                    If (LOr (LNotEqual (Arg1, Zero), LOr (LLess (Arg2, 3), LGreater (Arg2, 8))))
                    {
                        Store (0x3F, DBGC)
                    }
                    Else
                    {
                        Add (0x41, Arg2, Local0)
                        Store (Local0, DBGC)
                    }
                }
                Return (Buffer (One) { 0x00 })
            }
        }
    }
}
