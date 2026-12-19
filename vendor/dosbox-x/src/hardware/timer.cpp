/* Modified for nBOX-X on 2026-12-18. */

/*
 *  Copyright (C) 2002-2021  The DOSBox Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along
 *  with this program; if not, write to the Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>

#include "dosbox.h"
#include "inout.h"
#include "logging.h"
#include "pic.h"
#include "cpu.h"
#include "timer.h"
#include "setup.h"

static INLINE void BIN2BCD(uint16_t& val) {
	uint16_t temp=val%10 + (((val/10)%10)<<4)+ (((val/100)%10)<<8) + (((val/1000)%10)<<12);
	val=temp;
}

static INLINE void BCD2BIN(uint16_t& val) {
	uint16_t temp= (val&0x0f) +((val>>4)&0x0f) *10 +((val>>8)&0x0f) *100 +((val>>12)&0x0f) *1000;
	val=temp;
}

struct PIT_Block {
    struct read_counter_result {
        uint16_t          counter = 0xFFFFu;
        uint16_t          cycle = 0;          // cycle (Mode 3: 0 or 1)
    };

    uint8_t latched_timerstatus = 0;
    bool latched_timerstatus_locked = false;// the timer status can not be overwritten until it is read or the timer was reprogrammed.
    Bitu cntr = 0;          /* counter value written to 40h-42h as the interval. may take effect immediately (after port 43h) or after count expires */
    Bitu cntr_cur = 0;      /* current counter value in effect */
    pic_tickindex_t delay = 0;       /* interval (in ms) between one full count cycle */
    pic_tickindex_t start = 0;       /* time base (in ms) that cycle started at */
    pic_tickindex_t now = 0;         /* current time (in ms) */

    uint16_t read_latch = 0;  /* counter value, latched for read back */
    uint16_t write_latch = 0; /* counter value, written by host */

    enum class WriteState : uint8_t {
        WAIT_MSB = 0,   /* 0=write MSB, switch to LSB (midway through 16-bit write) */
        LSB_ONLY = 1,   /* 1=LSB only */
        MSB_ONLY = 2,   /* 2=MSB only */
        WAIT_LSB = 3    /* 3=write LSB, switch to MSB (initial state for 16-bit write) */
    };

    uint8_t mode = 0;         /* 8254 mode (mode 0 through 5 inclusive) */
    uint8_t read_state = 0;   /* 0=read MSB, switch to LSB, 1=LSB only, 2=MSB only, 3=read LSB, switch to MSB, latch next value */
    WriteState write_state = WriteState::WAIT_MSB;
    uint8_t cycle_base = 0;

    bool bcd = false;               /* BCD mode */
    bool go_read_latch = false;     /* reading should latch another value */
    bool new_mode = false;          /* a new mode has been written to port 43h for this timer */
    bool counterstatus_set = false; /* set by status_latch(), when using 8254 command to latch multiple counters */
    bool counting = false;          /* is counting (?) */
    bool update_count = false;      /* update count on completion */

    bool gate = true;       /* gate signal (IN) */
    bool output = true;     /* output signal (OUT) */

    read_counter_result     last_counter;       /* what to return when gate == false (not counting) */

    void set_output(bool on) {
        output = on;
        // TODO: Event callback
    }

    void set_next_counter(Bitu new_cntr) {
        update_count = true;
        cntr = new_cntr;
    }
    void set_active_counter(Bitu new_cntr) {
        assert(new_cntr != 0);
        if (mode == 2) { assert(new_cntr != 1); }

        cntr_cur = new_cntr;
        if (mode == 2)
            delay = ((pic_tickindex_t)(1000ul * (cntr_cur-1u))) / PIT_TICK_RATE; /* counts down to ONE, not ZERO */
        else
            delay = ((pic_tickindex_t)(1000ul * cntr_cur)) / PIT_TICK_RATE;

        /* Make sure the new counter value is returned if read back even if the gate is off!
         * Some games like to constantly reprogram PIT 2 with precise event timey stuff and
         * might shut the PC speaker PIT gate off during that time.
         *
         * Previous versions of this code failed to update the last_counter value when the
         * game wrote a new counter and the PIT gate was off, causing the game to read back a
         * stale counter value that was wrong.
         *
         * This fixes "Tony & Friends in Kellogg's Land" which does some rather weird elaborate
         * timing stuff with both PIT 0 (timer) and PIT 2 (PC speaker but the output is off) to
         * do its event timing and to modify the VGA DAC mask mid-frame precisely to do that
         * effect of making the bottom half look like there is water.
         * Ref: [https://github.com/joncampbell123/dosbox-x/issues/4467] */
        last_counter.cycle = 0;
        last_counter.counter = cntr_cur;
    }
    void latch_next_counter() {
        set_active_counter(cntr);
    }
    void reset_count_at(pic_tickindex_t t) {
        start = now = t;
        cycle_base = 0;
    }
    void restart_counter_at(pic_tickindex_t t,uint16_t counter) {
        pic_tickindex_t c_delay;

        /* NTS: Remember, the counter counts DOWN, not up, so the delay is how long it takes to get there */
        if (mode == 2)
            c_delay = ((pic_tickindex_t)(1000ull * (0xFFFFu - counter))) / PIT_TICK_RATE; /* counts down to ONE, not ZERO */
        else if (mode == 0 || mode == 4)
            c_delay = ((pic_tickindex_t)(1000ull * ((uint16_t)(cntr_cur - counter)))) / PIT_TICK_RATE;
        else
            c_delay = ((pic_tickindex_t)(1000ull * (0x10000u - counter))) / PIT_TICK_RATE;

        start = (t - c_delay);
    }
    void track_time(pic_tickindex_t t) {
        now = t;

        /* Mode 0 will always reset the count whether "new mode" or not.
         * Mode 1 will count down and stop. TODO: Writing a new counter without "new mode" starts another countdown? */
        /* if any periodic mode (Mode 2, 3, 4, 5), then process fully. */
        if (mode == 3) {
            const pic_tickindex_t half = delay / 2;

            if (now >= (start+half)) {
                cycle_base = (cycle_base + 1u) & 1u;
                start += half;

                if (update_count) {
                    latch_next_counter();
                    update_count = false;
                }

                if (now >= (start+half)) {
                    unsigned int cnt = (unsigned int)floor((now - start) / half);
                    cycle_base = (cycle_base + cnt) & 1u;
                    start += cnt * half;
                }
            }
        }
        else if (mode >= 2) {
            if (now >= (start+delay)) {
                start += delay;

                if (update_count) {
                    latch_next_counter();
                    update_count = false;
                }

                if (now >= (start+delay))
                    start += floor((now - start) / delay) * delay;
            }
        }

        if (now < start)
            now = start;
    }
    pic_tickindex_t reltime() const {
        return now - start;
    }

    void set_gate(bool on) {
        if (gate != on) {
            if (!on)/*on=false gate=true*/
                last_counter = read_counter();

            // restart aka "trigger" the counters
            switch (mode) {
                case 0:     /* Interrupt on Terminal Count */
                case 4:     /* Software Triggered Strobe */
                    restart_counter_at(now,last_counter.counter);
                    update_output_from_counter(read_counter());
                    break;
                case 1:     /* Hardware Triggered one-shot */
                    /* output goes LOW when triggered, returns HIGH when counter expires */
                    if (on) {
                        reset_count_at(now);
                        latch_next_counter();
                        set_output(false);
                    }
                    /* TODO */
                    break;
                case 2:     /* Rate Generator */
                case 3:     /* Square Wave Mode */
                    /* output goes HIGH immediately */
                    if (on) {
                        reset_count_at(now);
                        latch_next_counter();
                        set_output(true);
                    }
                    else {
                        set_output(true);
                    }
                    break;
                case 5:     /* Hardware Triggered Strobe */
                    if (on) {
                        reset_count_at(now);
                        latch_next_counter();
                        set_output(true);
                    }
                    break;
            }

            gate = on;
        }
    }

    void update_output_from_counter(const read_counter_result &res) {
        set_output(get_output_from_counter(res));
    }

    bool get_output_from_counter(const read_counter_result &res) {
        // Timer: [http://hackipedia.org/browse.cgi/Computer/Platform/PC%2c%20IBM%20compatible/Timer/8253/8254%20programmable%20interval%20timer%20%281993%2d09%29%2epdf]
        // PIC: [http://hackipedia.org/browse.cgi/Computer/Platform/PC%2c%20IBM%20compatible/Interrupt%20controller/8259/8259A%20Programmable%20Interrupt%20Controller%20%288259A%e2%88%958259A%2d2%29%20%281988%2d12%29%2epdf]
        //
        // Mode 0: Interrupt on Terminal Count
        //
        //    [new mode]  [begin count]                   [count==0]
        // ___                                             __________
        // XXX|___________________________________________|
        //
        // Mode 1: Hardware triggerable one-shot
        //
        //    [new mode]  [begin count]                   [count==0]
        // _______________                                 __________
        // XXX            |_______________________________|
        //
        // Mode 2: Rate generator
        //
        //    [new mode]  [begin count]                   [count==1]
        // ______________________________________________  __________
        // XXX                                           ||
        // Mode 3: Square wave
        //
        //    [new mode]  [begin count]   [count=0]       [count==0] counts down by 2
        // _______________________________                 _________
        // XXX                            |_______________|
        //
        // Mode 4: Software Triggered Interrupt (looks like mode 2) but writing a new counter takes effect right away

        switch (mode) {
            case 0:
                if (new_mode) return false;
                if (res.cycle != 0u/*index > delay*/) return true;
                else return false;
            case 1:
                if (new_mode) return true;
                if (res.cycle != 0u/*index > delay*/) return true;
                else return false;
            case 2:
                if (new_mode) return true;
                return res.counter != 1;
            case 3:
                if (new_mode) return true;
                return res.cycle == 0;
            case 4:
            case 5:
                if (new_mode) return true;
                return res.counter != 0;
            default:
                break;
        }

        return true;
    }

    read_counter_result read_counter() const {//This assumes you call track_time()
        if (!gate || new_mode || (mode == 0 && write_state == WriteState::WAIT_MSB)/*mode 0 midway through 16-bit write also halts counter*/)
            return last_counter;

        const pic_tickindex_t index = reltime();
        read_counter_result ret;

        switch (mode) {
            case 0:		/* Interrupt on Terminal Count */
            case 4:		/* Software Triggered Strobe */
                {
                    /* Counter keeps on counting after passing terminal count */
                    const uint64_t elapsed_ticks = (uint64_t)((index * PIT_TICK_RATE) / 1000.0);

                    if (bcd)
                        ret.counter = (uint16_t)((cntr_cur - (elapsed_ticks % 10000ul) + 10000ul) % 10000ul);
                    else
                        ret.counter = (uint16_t)(cntr_cur - elapsed_ticks);

                    ret.cycle = index > delay ? 1 : 0;
                }
                break;
            case 5:     /* Hardware Triggered Strobe */
            case 1:     /* Hardware Retriggerable one-shot */
                if (index > delay) { // has timed out
                    ret.counter = 0xFFFF;
                    ret.cycle = 1;
                }
                else {
                    ret.counter = (uint16_t)(cntr_cur - (index * (PIT_TICK_RATE / 1000.0)));
                    ret.cycle = 0;
                }
                break;
            case 2:		/* Rate Generator */
                ret.counter = (uint16_t)(cntr_cur - ((pic_tickfmod(index,delay) / delay) * cntr_cur));
                break;
            case 3:		/* Square Wave Rate Generator */
                {
                    pic_tickindex_t tmp = pic_tickfmod(index,delay) * 2;

                    if (tmp < 0) {
                        fprintf(stderr,"tmp %.9f index %.9f delay %.9f now %.3f start %.3f\n",(double)tmp,(double)index,(double)delay,(double)now,(double)start);
                        abort();
                    }

                    ret.cycle = cycle_base;
                    if (tmp >= delay) {
                        tmp -= delay;
                        ret.cycle = (ret.cycle + 1u) & 1u;
                    }

                    ret.counter = ((uint16_t)(cntr_cur - ((tmp * cntr_cur) / delay))) & 0xFFFEu; /* always even value */
                }
                break;
            default:
                break;
        }

        return ret;
    }
};

static PIT_Block pit[3];

unsigned long PIT_TICK_RATE = PIT_TICK_RATE_IBM;

static void PIT0_Event(Bitu /*val*/) {
	/* HACK: Despite edge trigger, force IRQ */
	PIC_DeActivateIRQ(0);
	PIC_ActivateIRQ(0);

	/* NTS: "Days of Thunder" leaves PIT 0 in mode 1 for some reason, which triggers once and then stops. "start" does not advance in that mode.
	 *      For any non-periodic mode, this code would falsely detect an ever increasing error and act badly. */
	if (pit[0].mode == 2 || pit[0].mode == 3) {
		pit[0].track_time(PIC_FullIndex());

		/* event timing error checking */
		pic_tickindex_t err = PIC_GetCurrentEventTime() - pit[0].start;

#if 0//change if debug information wanted
		if (fabs(err) >= (0.5 / CPU_CycleMax))
			LOG_MSG("PIT0_Event timing error %.6fms for delay %.6fms now %.6fms start %.6fms mode %u",
				(double)err,(double)pit[0].delay,(double)PIC_GetCurrentEventTime(),(double)pit[0].start,pit[0].mode);
#endif

		pic_tickindex_t finaldelay = pit[0].delay - (err * 0.05);

		if (finaldelay <= 0) { /* do not emit delays of zero */
			// Uncomment this line below if you need to debug negative delays
			//LOG_MSG("PIT0_Event delay value negative (%.6fms), reset to 0", (double)finaldelay);

			// speed it up!
			finaldelay = pit[0].delay * 0.95;
		}

		PIC_AddEvent(PIT0_Event,finaldelay);
	}
}

uint32_t PIT0_GetAssignedCounter() {
    return (uint32_t)pit[0].cntr;
}

static bool counter_output(Bitu counter) {
	PIT_Block *p = &pit[counter];
    p->track_time(PIC_FullIndex());

    PIT_Block::read_counter_result res = p->last_counter = p->read_counter();
    p->update_output_from_counter(res);

    return p->output;
}
static void status_latch(Bitu counter) {
	PIT_Block * p=&pit[counter];

	// the timer status can not be overwritten until it is read or the timer was 
	// reprogrammed.
	if(!p->latched_timerstatus_locked) {
		p->latched_timerstatus=0;
		// Timer Status Word
		// 0: BCD 
		// 1-3: Timer mode
		// 4-5: read/load mode
		// 6: "NULL" - this is 0 if "the counter value is in the counter" ;)
		// should rarely be 1 (i.e. on exotic modes)
		// 7: OUT - the logic level on the Timer output pin
		if(p->bcd)p->latched_timerstatus|=0x1;
		p->latched_timerstatus|=((p->mode&7)<<1);
		if((p->read_state==0)||(p->read_state==3)) p->latched_timerstatus|=0x30;
		else if(p->read_state==1) p->latched_timerstatus|=0x10;
		else if(p->read_state==2) p->latched_timerstatus|=0x20;
		if(counter_output(counter)) p->latched_timerstatus|=0x80;
		if(p->new_mode) p->latched_timerstatus|=0x40;
		// The first thing that is being read from this counter now is the
		// counter status.
		p->counterstatus_set=true;
		p->latched_timerstatus_locked=true;
	}
}

static void counter_latch(Bitu counter,bool do_latch=true) {
	PIT_Block *p = &pit[counter];

    p->track_time(PIC_FullIndex());

    PIT_Block::read_counter_result res = p->last_counter = p->read_counter();
    p->update_output_from_counter(res);

    if (do_latch) {
        p->go_read_latch = false;
        p->read_latch = res.counter;
    }

    if (counter == 0/*IRQ 0*/) {
        if (p->output)
            PIC_ActivateIRQ(0);
        else
            PIC_DeActivateIRQ(0);
    }
}

void TIMER_IRQ0Poll() {
    counter_latch(0,false/*do not latch*/);
}

// 8254 real hardware notes:
// True to Intel documentation, mode 0 halts the count upon writing the mode byte, and it also
// halts the count when given the first byte of a 16-bit count written to the timer. Reading
// the counter during this state does not start it. Writing the mode byte again does not start
// it. Twiddling the BCD bit back and forth (1996, Pyromania demoscene entry) does nothing.
//
// NOTES, 1996 demoscene entry "Pyromania":
// - At the start of the credits section (animation followed by credits), the demo will hang
//   and not continue. This is caused by misprogramming the 8254 PIT 0 in a way that causes
//   all IRQ 0 timer interrupts to cease. The demo appears to write the mode 0 interval as
//   expected, but then writes the first byte again (that's a total of 3 bytes). That leaves
//   the 8254 in the halted case waiting for the other byte. The demo also uses a delay loop
//   that uses a combined call to INT 1Ah to read BIOS_TIMER and the high byte of the counter
//   value to wait a specific period of time. However in this state the timer counter is not
//   ticking, and the lack of IRQ 0 means the IRQ 0 interrupt handler is not there to increment
//   BIOS_TIMER, therefore nothing happens. Also noted is that the demo, for whatever reason,
//   sets the mode byte twice, once normally, and then again with the BCD mode set. Therefore,
//   emulation is correct that the demo will hang at that point and the hang is not DOSBox-X's
//   fault.
//
//   This is either the result of extremely sloppy code that happened to work on the democoder's
//   machine (non-Intel hardware that minimally implements a 8254?) or perhaps a race condition
//   between the program and its own IRQ 0 interrupt.
//
//   Additional notes from testing: It is indeed some sort of race condition. There is code to
//   set PIT 0 to mode 2 counter 0 momentarily before going back to mode 0. Interrupts are
//   enabled at that point, which may be interrupted at that key point.
//
//   Additional notes: Indeed, the problem is that a flaw in this code at the time acted upon
//   the demo's programming of PIT 0 mode 2 counter == 0 momentarily, then switching back to
//   mode 0. When the demo wrote the first byte of the 16-bit count, an interrupt occurred
//   immediately, and the IRQ wrote the count in the middle, then returned for the code to
//   write the second byte. This race condition confused the 8254. Fixing the code not to do
//   that fixes the demo crash.
static void write_latch(Bitu port,Bitu val,Bitu /*iolen*/) {
	Bitu counter=port-0x40;
	PIT_Block * p=&pit[counter];

	switch (p->write_state) {
		case PIT_Block::WriteState::WAIT_MSB:
			p->write_latch = p->write_latch | ((val & 0xff) << 8);
			p->write_state = PIT_Block::WriteState::WAIT_LSB;
			break;
		case PIT_Block::WriteState::WAIT_LSB:
			p->write_latch = val & 0xff;
			p->write_state = PIT_Block::WriteState::WAIT_MSB;
			if (p->mode == 0 || p->mode == 4) counter_latch(counter,false);
			break;
		case PIT_Block::WriteState::LSB_ONLY:
			p->write_latch = val & 0xff;
			break;
		case PIT_Block::WriteState::MSB_ONLY:
			p->write_latch = (val & 0xff) << 8;
			break;
	}
	/* Keep both bytes in packed BCD while a two-byte write is in progress.
	 * Converting after the first byte corrupts the value assembled by the
	 * second byte. */
	if (p->bcd && p->write_state != PIT_Block::WriteState::WAIT_MSB)
		BCD2BIN(p->write_latch);
	if (p->write_state != PIT_Block::WriteState::WAIT_MSB) {
		// Intel 8254 datasheet says the counter output latch holds the count
		// until it is read or *the counter is reprogrammed*. This counts as
		// reprogramming the counter. Therefore...
		p->go_read_latch = true;
		p->counting = true;

		p->track_time(PIC_FullIndex());

		if (p->write_latch == 0) {
			if (p->bcd == false)
				p->set_next_counter(0x10000);
			else
				p->set_next_counter(10000/*check this*/);
		}
		else if (p->write_latch == 1 && (p->mode == 2/*rate generator*/ || p->mode == 3/*square wave, count by 2*/)) { /* counter==1 and mode==3 makes a low frequency buzz (Paratrooper) */
			if (p->bcd == false)
				p->set_next_counter(0x10001);
			else
				p->set_next_counter(10001/*check this*/);
		}
		else {
			p->set_next_counter(p->write_latch);
		}

		if (p->new_mode || p->mode == 0 || p->mode == 4) {
			p->reset_count_at(PIC_FullIndex());
			p->latch_next_counter();

			if (counter == 0) {
				PIC_RemoveEvents(PIT0_Event);
				PIC_AddEvent(PIT0_Event,p->delay);

				counter_output(counter);
				if(pit[counter].output)
					PIC_ActivateIRQ(0);
				else
					PIC_DeActivateIRQ(0);
			}
		}
		else {
			// In periodic modes a replacement count takes effect on the next cycle.
			if (p->mode == 2 || p->mode == 3) {
				p->update_count=true;
				return;
			}

			if (p->mode == 0 || p->mode == 1 || p->mode == 4) {
				/* Mode 0 is the only mode NOT to wait for the current counter to finish if you write another counter value
				 * according to the Intel 8254 datasheet.
				 *
				 * For timer 0 (system timer) this is used by DoWhackaDo as a sort of one-shot timer interrupt.
				 * For timer 2 (PC speaker) this is used to do PWM "realsound" digitized speech in some games. */
			}
			else {
				// this debug message will help development trace down cases where writing without a new mode
				// would incorrectly restart the counter instead of letting the current count complete before
				// writing a new one.
				LOG(LOG_PIT,LOG_NORMAL)("WARNING: Writing counter %u in mode %u counter 0x%x without writing port 43h not yet supported, will be handled as if new mode and reset of the cycle",(int)counter,(int)p->mode,(int)p->cntr);
			}
		}


		p->new_mode=false;
	}
	else { /* write state == 0 */
		/* If a new count is written to the Counter, it will be
		 * loaded on the next CLK pulse and counting will con-
		 * tinue from the new count. If a two-byte count is writ-
		 * ten, the following happens:
		 * 1) Writing the first byte disables counting. OUT is set
		 * low immediately (no clock pulse required)
		 * 2) Writing the second byte allows the new count to
		 * be loaded on the next CLK pulse. */
		if (p->mode == 0 || p->mode == 4) {
			if (counter == 0) {
				PIC_RemoveEvents(PIT0_Event);

				counter_output(counter);
				if(pit[counter].output)
					PIC_ActivateIRQ(0);
				else
					PIC_DeActivateIRQ(0);
			}
			p->update_count = false;
		}
	}
}

static Bitu read_latch(Bitu port,Bitu /*iolen*/) {
	uint32_t counter=(uint32_t)(port-0x40);
	uint8_t ret=0;

	/* FIXME: This design does make it very difficult to return one status per counter if the guest
	 *        asks the PIT to latch status for more than one counter! */
	if(GCC_UNLIKELY(pit[counter].counterstatus_set)){
		pit[counter].counterstatus_set = false;
		pit[counter].latched_timerstatus_locked = false;
		ret = pit[counter].latched_timerstatus;
	} else {
		if (pit[counter].go_read_latch == true)
			counter_latch(counter);

		if( pit[counter].bcd == true) BIN2BCD(pit[counter].read_latch);

		switch (pit[counter].read_state) {
		case 0: /* read MSB & return to state 3 */
			ret=(pit[counter].read_latch >> 8) & 0xff;
			pit[counter].read_state = 3;
			pit[counter].go_read_latch = true;
			break;
		case 3: /* read LSB followed by MSB */
			ret = pit[counter].read_latch & 0xff;
			pit[counter].read_state = 0;
			break;
		case 1: /* read LSB */
			ret = pit[counter].read_latch & 0xff;
			pit[counter].go_read_latch = true;
			break;
		case 2: /* read MSB */
			ret = (pit[counter].read_latch >> 8) & 0xff;
			pit[counter].go_read_latch = true;
			break;
		default:
			E_Exit("Timer.cpp: error in readlatch");
			break;
		}
		if( pit[counter].bcd == true) BCD2BIN(pit[counter].read_latch);
	}
	return ret;
}

static void write_p43(Bitu /*port*/,Bitu val,Bitu /*iolen*/) {
//LOG(LOG_PIT,LOG_ERROR)("port 43 %X",val);
	Bitu latch=(val >> 6) & 0x03;
	switch (latch) {
	case 0:
	case 1:
	case 2:
		if ((val & 0x30) == 0) {
			/* Counter latch command */
			counter_latch(latch);
		} else {
			// NTS: Do not latch counter here. Some DOS games rely on latching a counter,
			//      setting a control word, then reading the latched value later.
			//
			//      Calling reset_count_at() and latching here will cause Lemmings to program a
			//      very high interrupt rate and hang. Lemmings appears to do a mode == 0
			//      timer count down from 0xFFFF, set the control word to latch PIT 0,
			//      then program mode == 2, then read back the latched value, then
			//      NOT the value and program it with mode == 2 into the counter of PIT 0
			//      as the tick rate. reset_count_at() after latch causes Lemmings to read back
			//      0xFFFC, which when NOT'd and written back, becomes 0x0003, and therefore
			//      a very high tick rate that prevents it from working.
			//
			//      Because of this latching across control words behavior, this code must
			//      not set the go_read_latch flag either.
			//
			//      Intel 8254 PIT datasheet:
			//
			//      "The selected Counter's output latch (OL) latches the count at the time the
			//      Counter Latch Command is received. The count is held in the latch until it is
			//      read by the CPU (or until the Counter is reprogrammed). The count is then
			//      unlatched automatically and the OL returns to "following" the counting element (CE)".
			//
			//      So the datasheet, and the behavior of Lemmings, confirms that the latch stays
			//      in effect even if you write the control word.

			// save the current count value to be re-used in undocumented newmode
			counter_latch(latch,false); /* update counter but do not affect held counter if latched by program */
			pit[latch].bcd = (val&1)>0;   
			if (val & 1) {
				if(pit[latch].cntr>=9999) pit[latch].cntr=9999;
			}

			// Timer is being reprogrammed, unlock the status
			if(pit[latch].counterstatus_set) {
				pit[latch].counterstatus_set=false;
				pit[latch].latched_timerstatus_locked=false;
			}
			// Do not call reset_count_at() here, it causes problems.
			// When the mode byte is written, count stops. When the new count is written, THEN call reset_count_at()
			pit[latch].update_count = false;
			pit[latch].counting = false;
			pit[latch].read_state  = (val >> 4) & 0x03;
			pit[latch].write_state = static_cast<PIT_Block::WriteState>((val >> 4) & 0x03);
			uint8_t mode             = (val >> 1) & 0x07;
			if (mode > 5)
				mode -= 4; //6,7 become 2 and 3

			pit[latch].mode = mode;

			/* If the line goes from low to up => generate irq. 
			 *      ( BUT needs to stay up until acknowledged by the cpu!!! therefore: )
			 * If the line goes to low => disable irq.
			 * Mode 0 starts with a low line. (so always disable irq)
			 * Mode 2,3 start with a high line.
			 * counter_output tells if the current counter is high or low 
			 * So actually a mode 3 timer enables and disables irq al the time. (not handled) */

			if (latch == 0) {
				PIC_RemoveEvents(PIT0_Event);

				counter_output(latch);
				if(pit[latch].output)
					PIC_ActivateIRQ(0);
				else
					PIC_DeActivateIRQ(0);
			}
			pit[latch].new_mode = true;
		}
		break;
    case 3:
		if ((val & 0x20)==0) {	/* Latch multiple pit counters */
			if (val & 0x02) counter_latch(0);
			if (val & 0x04) counter_latch(1);
			if (val & 0x08) counter_latch(2);
		}
		// status and values can be latched simultaneously
		if ((val & 0x10)==0) {	/* Latch status words */
			// but only 1 status can be latched simultaneously
			if (val & 0x02) status_latch(0);
			else if (val & 0x04) status_latch(1);
			else if (val & 0x08) status_latch(2);
		}
		break;
	}
}

void TIMER_SetGate2(bool in) {
	pit[2].track_time(PIC_FullIndex());
	pit[2].set_gate(in);
}

bool TIMER_GetOutput2() {
	return counter_output(2);
}

static IO_ReadHandleObject ReadHandler;
static IO_WriteHandleObject WriteHandler[3];

void TIMER_BIOS_INIT_Configure() {
	PIC_RemoveEvents(PIT0_Event);
	PIC_DeActivateIRQ(0);
	PIC_EdgeTrigger(0,true);

	/* Setup Timer 0 */
    pit[0].output = true;
    pit[0].gate = true;
	pit[0].cntr = 0x10000;
	pit[0].write_state = PIT_Block::WriteState::WAIT_LSB;
	pit[0].read_state = 3;
	pit[0].read_latch = 0;
	pit[0].write_latch = 0;
	pit[0].mode = 3;
	pit[0].bcd = false;
	pit[0].go_read_latch = true;
	pit[0].counterstatus_set = false;
	pit[0].update_count = false;
	pit[0].reset_count_at(PIC_FullIndex());
    pit[0].track_time(PIC_FullIndex());

    pit[1].output = true;
    pit[1].gate = true;
	pit[1].bcd = false;
	pit[1].read_state = 1;
	pit[1].go_read_latch = true;
	pit[1].cntr = 18;
	pit[1].mode = 2;
	pit[1].write_state = PIT_Block::WriteState::WAIT_LSB;
	pit[1].counterstatus_set = false;
	pit[1].reset_count_at(PIC_FullIndex());
    pit[1].track_time(PIC_FullIndex());

	pit[2].output = true;
	pit[2].gate = false;
	pit[2].cntr = PIT_TICK_RATE / 903; // IBM PC speaker default
	pit[2].read_latch = pit[2].cntr;
	pit[2].write_state = PIT_Block::WriteState::WAIT_LSB;
	pit[2].read_state = 3;
	pit[2].mode = 3;
	pit[2].bcd = false;
	pit[2].go_read_latch = true;
	pit[2].counterstatus_set = false;
	pit[2].counting = false;
	pit[2].reset_count_at(PIC_FullIndex());

	pit[0].latch_next_counter();
	pit[1].latch_next_counter();
	pit[2].latch_next_counter();
	PIC_AddEvent(PIT0_Event,pit[0].delay);
}

void TIMER_OnPowerOn(Section*) {
	ReadHandler.Uninstall();
	for (auto &handler : WriteHandler) handler.Uninstall();
	WriteHandler[0].Install(0x40,write_latch,IO_MB);
	WriteHandler[1].Install(0x42,write_latch,IO_MB);
	WriteHandler[2].Install(0x43,write_p43,IO_MB);
	ReadHandler.Install(0x40,read_latch,IO_MB,3);
}

void TIMER_Destroy(Section*) {
	PIC_RemoveEvents(PIT0_Event);
}

void TIMER_Init() {
	Bitu i;

	LOG(LOG_MISC,LOG_DEBUG)("TIMER_Init()");

    PIT_TICK_RATE = PIT_TICK_RATE_IBM;

	for (i=0;i < 3;i++) {
		pit[i].cntr = 0x10000;
		pit[i].write_state = PIT_Block::WriteState::WAIT_MSB;
		pit[i].read_state = 0;
		pit[i].read_latch = 0;
		pit[i].write_latch = 0;
		pit[i].mode = 0;
		pit[i].bcd = false;
		pit[i].go_read_latch = false;
		pit[i].counterstatus_set = false;
		pit[i].update_count = false;
        pit[i].latch_next_counter();
	}

	AddExitFunction(AddExitFunctionFuncPair(TIMER_Destroy));
	AddVMEventFunction(VM_EVENT_POWERON, AddVMEventFunctionFuncPair(TIMER_OnPowerOn));
}
