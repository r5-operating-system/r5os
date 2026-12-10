#include <math.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_x86_cpu.h>
// SPDX-SnippetEnd


#if __FMA__

double fma(double x, double y, double z)
{
	__asm__ ("vfmadd132sd %1, %2, %0" : "+x" (x) : "x" (y), "x" (z));
	return x;
}

#elif __FMA4__

double fma(double x, double y, double z)
{
	__asm__ ("vfmaddsd %3, %2, %1, %0" : "=x" (x) : "x" (x), "x" (y), "x" (z));
	return x;
}

#else

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define fma r5_fma_c
// SPDX-SnippetEnd
#include "../fma.c"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#undef fma


static double __attribute__((target("fma")))
r5_fma_fma3(double x, double y, double z)
{
	__asm__ ("vfmadd132sd %1, %2, %0" : "+x" (x) : "x" (y), "x" (z));
	return x;
}


static double __attribute__((target("fma4")))
r5_fma_fma4(double x, double y, double z)
{
	__asm__ ("vfmaddsd %3, %2, %1, %0" : "=x" (x) : "x" (x), "x" (y), "x" (z));
	return x;
}


static double (*r5_fma_impl)(double, double, double);


double
fma(double x, double y, double z)
{
	double (*fn)(double, double, double)
		= __atomic_load_n(&r5_fma_impl, __ATOMIC_ACQUIRE);
	if (fn == 0) {
		uint32_t flags = r5_x86_cpu_flags();
		if ((flags & R5_CPU_FMA) != 0)
			fn = r5_fma_fma3;
		else if ((flags & R5_CPU_FMA4) != 0)
			fn = r5_fma_fma4;
		else
			fn = r5_fma_c;
		__atomic_store_n(&r5_fma_impl, fn, __ATOMIC_RELEASE);
	}
	return fn(x, y, z);
}
// SPDX-SnippetEnd

#endif
