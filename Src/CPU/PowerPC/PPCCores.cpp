/**
 ** Supermodel
 ** A Sega Model Series Arcade Emulator.
 **
 ** This file is part of Supermodel.
 **
 ** Supermodel is free software: you can redistribute it and/or modify it under
 ** the terms of the GNU General Public License as published by the Free
 ** Software Foundation, either version 3 of the License, or (at your option)
 ** any later version.
 **
 ** Supermodel is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 ** more details.
 **
 ** You should have received a copy of the GNU General Public License along
 ** with Supermodel.  If not, see <http://www.gnu.org/licenses/>.
 **/

/*
 * PPCCores.cpp
 *
 * Further copies of the PowerPC core, each with state of its own. See
 * PPCCore.h.
 */

// Everything ppc.cpp includes, so that inside the namespaces only its code is
#include "PPCCore.h"
#include <cfenv>
#include <climits>
#include <cmath>
#include <cstring>
#include <algorithm>
#include "Supermodel.h"
#include "CPU/Bus.h"

extern const PPCCore ppc_core;	// ppc.cpp's own

// The forward declarations keep calls inside a copy from reaching ppc.h's functions
#define PPC_COPY_DECLARATIONS \
	extern const PPCCore ppc_core; \
	void ppc_reset(void); \
	UINT32 ppc_get_pc(void); \
	void ppc_set_irq_line(int irqline); \
	void ppc_add_cycles(int cycles); \
	UINT64 ppc_total_cycles(void);

namespace PPCCopy1
{
PPC_COPY_DECLARATIONS
#include "ppc.cpp"
}

namespace PPCCopy2
{
PPC_COPY_DECLARATIONS
#include "ppc.cpp"
}

namespace PPCCopy3
{
PPC_COPY_DECLARATIONS
#include "ppc.cpp"
}

const PPCCore &PPCCore::Get(unsigned n)
{
	switch (n)
	{
	case 1:		return PPCCopy1::ppc_core;
	case 2:		return PPCCopy2::ppc_core;
	case 3:		return PPCCopy3::ppc_core;
	default:	return ::ppc_core;
	}
}
