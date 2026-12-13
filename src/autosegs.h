/*
** autosegs.h
** Arrays built at link-time
**
**---------------------------------------------------------------------------
** Copyright 1998-2006 Randy Heit
** All rights reserved.
**
** Redistribution and use in source and binary forms, with or without
** modification, are permitted provided that the following conditions
** are met:
**
** 1. Redistributions of source code must retain the above copyright
**    notice, this list of conditions and the following disclaimer.
** 2. Redistributions in binary form must reproduce the above copyright
**    notice, this list of conditions and the following disclaimer in the
**    documentation and/or other materials provided with the distribution.
** 3. The name of the author may not be used to endorse or promote products
**    derived from this software without specific prior written permission.
**
** THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
** IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
** OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
** IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
** INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
** NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
** DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
** THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
** (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
** THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
**---------------------------------------------------------------------------
**
*/

#ifndef AUTOSEGS_H
#define AUTOSEGS_H

#define REGMARKER(x) (x)
typedef void *REGINFO;

#ifdef __EMSCRIPTEN__
// wasm-ld doesn't keep the head/tail marker objects at the ends of each
// section, but it does define __start_<section>/__stop_<section>. Map the
// markers onto those bounds: "head" is one slot before the first entry
// (iteration pre-increments) and "tail" is the end of the section.
extern "C"
{
	extern REGINFO __start_areg[], __stop_areg[];
	extern REGINFO __start_creg[], __stop_creg[];
	extern REGINFO __start_greg[], __stop_greg[];
	extern REGINFO __start_mreg[], __stop_mreg[];
	extern REGINFO __start_yreg[], __stop_yreg[];
}
#define ARegHead (__start_areg[-1])
#define ARegTail (__stop_areg[0])
#define CRegHead (__start_creg[-1])
#define CRegTail (__stop_creg[0])
#define GRegHead (__start_greg[-1])
#define GRegTail (__stop_greg[0])
#define MRegHead (__start_mreg[-1])
#define MRegTail (__stop_mreg[0])
#define YRegHead (__start_yreg[-1])
#define YRegTail (__stop_yreg[0])
#else
// List of Action functons
extern REGINFO ARegHead;
extern REGINFO ARegTail;

// List of TypeInfos
extern REGINFO CRegHead;
extern REGINFO CRegTail;

// List of properties
extern REGINFO GRegHead;
extern REGINFO GRegTail;

// List of variables
extern REGINFO MRegHead;
extern REGINFO MRegTail;

// List of MAPINFO map options
extern REGINFO YRegHead;
extern REGINFO YRegTail;
#endif

class FAutoSegIterator
{
	public:
		FAutoSegIterator(REGINFO &head, REGINFO &tail)
		{
			// Weirdness. Mingw's linker puts these together backwards.
			if (&head <= &tail)
			{
				Head = &head;
				Tail = &tail;
			}
			else
			{
				Head = &tail;
				Tail = &head;
			}
			Probe = Head;
		}
		REGINFO operator*() const
		{
			// The end of the section reads as NULL, which ends iteration.
			return Probe < Tail ? *Probe : 0;
		}
		FAutoSegIterator &operator++()
		{
			do
			{
				++Probe;
			} while (*Probe == 0 && Probe < Tail);
			return *this;
		}
		void Reset()
		{
			Probe = Head;
		}

	protected:
		REGINFO *Probe;
		REGINFO *Head;
		REGINFO *Tail;
};

#endif
