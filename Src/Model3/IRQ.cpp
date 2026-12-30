/**
 ** Supermodel
 ** A Sega Model 3 Arcade Emulator.
 ** Copyright 2011 Bart Trzynadlowski, Nik Henson 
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
 * IRQ.cpp
 * 
 * Model 3 IRQ controller. Implementation of the CIRQ class.
 *
 * To-Do List:
 * -----------
 * - When a proper OO CPU core is added, the CPU object should be hooked to the
 *   IRQ controller to assert/deassert the PowerPC IRQ line. Right now, we call
 *   the machine's PPC core through its function table (PPCCore).
 */

#include "IRQ.h"

#include "Supermodel.h"


/******************************************************************************
 Save States
******************************************************************************/

void CIRQ::SaveState(CBlockFile *SaveState)
{
	SaveState->NewBlock("IRQ", __FILE__);
	SaveState->Write(&irqEnable, sizeof(irqEnable));
	SaveState->Write(&irqState, sizeof(irqState));
}

void CIRQ::LoadState(CBlockFile *SaveState)
{
	if (Result::OKAY != SaveState->FindBlock("IRQ"))
	{
		ErrorLog("Unable to load IRQ controller state. Save state file is corrupt.");
		return;
	}
	
	SaveState->Read(&irqEnable, sizeof(irqEnable));
	SaveState->Read(&irqState, sizeof(irqState));
}


/******************************************************************************
 Emulation Functions
******************************************************************************/

void CIRQ::Assert(uint16_t irqBits)
{
	irqState |= irqBits;
	if ((irqState&irqEnable))	// low 8 bits are maskable interrupts
		m_ppc->set_irq_line(1);
	if ((irqState&(~0xFF)))		// any non-maskable interrupts pending?
		m_ppc->set_irq_line(1);
}

void CIRQ::Deassert(uint16_t irqBits)
{
	irqState &= ~irqBits;
	if (!(irqState & irqEnable) && !(irqState & (~0xFF)))
		m_ppc->set_irq_line(0);	// if no pending IRQs, deassert CPU IRQ line
}

void CIRQ::WriteIRQEnable(UINT8 data)
{
	irqEnable = (unsigned) data;

	// The CPU's IRQ line is high whenever an enabled IRQ is pending, so a mask
	// write must update it: unmasking an IRQ that's already pending raises the
	// line at once. Sega Rally 2 relies on this: the sound IRQ (the USART's TxRDY)
	// is pending whenever the USART can take a byte, and the game unmasks it at
	// 78670 when it has a sound command to send.
	m_ppc->set_irq_line(((irqState & irqEnable) || (irqState & ~0xFF)) ? 1 : 0);
}

UINT8 CIRQ::ReadIRQEnable(void) const
{
	return (UINT8) (irqEnable&0xFF);
}

UINT8 CIRQ::ReadIRQState(void) const
{
	return (UINT8) (irqState&0xFF);
}

void CIRQ::Reset(void)
{
	irqEnable = 0;	// disable all
	irqState = 0;	// no IRQs pending
}


/******************************************************************************
 Configuration, Initialization, and Shutdown
******************************************************************************/

void CIRQ::Init(const PPCCore &ppc)
{
	m_ppc = &ppc;
}

CIRQ::CIRQ(void) :
	m_ppc(&PPCCore::Get(0)),
	irqEnable(0),
	irqState(0)
{	
	DebugLog("Built IRQ controller\n");
}

/*
 * CIRQ::~CIRQ(void):
 *
 * Destructor.
 */
CIRQ::~CIRQ(void)
{	
	DebugLog("Destroyed IRQ controller\n");
}
