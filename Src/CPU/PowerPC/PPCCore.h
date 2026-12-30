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
 * PPCCore.h
 *
 * The PowerPC core of ppc.cpp keeps its state in static variables, which is
 * fast but makes it one processor. For linked cabinets (Model3/LinkedModel3.h)
 * PPCCores.cpp compiles it again for each further machine, and a machine calls
 * its own through this table. The functions are ppc.h's.
 */

#ifndef INCLUDED_PPCCORE_H
#define INCLUDED_PPCCORE_H

#include "ppc.h"

struct PPCCore
{
	static constexpr unsigned COUNT = 4;

	// Core n, 0 to COUNT - 1. The first is ppc.h's (and the debugger's).
	static const PPCCore &Get(unsigned n);

	void	(*init)(const PPC_CONFIG *config);
	void	(*attach_bus)(class IBus *BusPtr);
	void	(*set_idle_skip)(UINT32 ramSize);
	void	(*set_fetch)(PPC_FETCH_REGION *fetch);
	void	(*reset)(void);
	int		(*execute)(int cycles);
	void	(*add_cycles)(int cycles);
	UINT64	(*total_cycles)(void);
	void	(*set_irq_line)(int irqline);
	int		(*get_cycles_per_sec)(void);
	int		(*get_bus_freq_multipler)(void);
	void	(*set_timer_ratio)(int ratio);
	void	(*save_state)(class CBlockFile *SaveState);
	void	(*load_state)(class CBlockFile *SaveState);
};

#endif	// INCLUDED_PPCCORE_H
