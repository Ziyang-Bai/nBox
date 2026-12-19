/* Modified for nBOX-X on 2026-12-19. */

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

#include "dosbox.h"
#include "callback.h"
#include "logging.h"
#include "mem.h"
#include "bios.h"
#include "keyboard.h"
#include "regs.h"
#include "inout.h"
#include "pic.h"
#include "cpu.h"

static Bitu call_int16 = 0,call_irq1 = 0,irq1_ret_ctrlbreak_callback = 0;

/* Nice table from BOCHS i should feel bad for ripping this */
#define none 0
typedef struct {
  uint16_t normal;
  uint16_t shift;
  uint16_t control;
  uint16_t alt;
} scancode_tbl;

static const scancode_tbl scan_to_scanascii[MAX_SCAN_CODE + 1] = {
//      normal, shift , ctrl  , alt
      {   none,   none,   none,   none },
      { 0x011b, 0x011b, 0x011b, 0x01f0 }, /*  1 escape */
      { 0x0231, 0x0221,   none, 0x7800 }, /*  2 1! */
      { 0x0332, 0x0340, 0x0300, 0x7900 }, /*  3 2@ */
      { 0x0433, 0x0423,   none, 0x7a00 }, /*  4 3# */
      { 0x0534, 0x0524,   none, 0x7b00 }, /*  5 4$ */
      { 0x0635, 0x0625,   none, 0x7c00 }, /*  6 5% */
      { 0x0736, 0x075e, 0x071e, 0x7d00 }, /*  7 6^ */
      { 0x0837, 0x0826,   none, 0x7e00 }, /*  8 7& */
      { 0x0938, 0x092a,   none, 0x7f00 }, /*  9 8* */
      { 0x0a39, 0x0a28,   none, 0x8000 }, /* 0a 9( */
      { 0x0b30, 0x0b29,   none, 0x8100 }, /* 0b 0) */
      { 0x0c2d, 0x0c5f, 0x0c1f, 0x8200 }, /* 0c -_ */
      { 0x0d3d, 0x0d2b,   none, 0x8300 }, /* 0d =+ */
      { 0x0e08, 0x0e08, 0x0e7f, 0x0ef0 }, /* 0e backspace */
      { 0x0f09, 0x0f00, 0x9400,   none }, /* 0f tab */
      { 0x1071, 0x1051, 0x1011, 0x1000 }, /* 10 Q */
      { 0x1177, 0x1157, 0x1117, 0x1100 }, /* 11 W */
      { 0x1265, 0x1245, 0x1205, 0x1200 }, /* 12 E */
      { 0x1372, 0x1352, 0x1312, 0x1300 }, /* 13 R */
      { 0x1474, 0x1454, 0x1414, 0x1400 }, /* 14 T */
      { 0x1579, 0x1559, 0x1519, 0x1500 }, /* 15 Y */
      { 0x1675, 0x1655, 0x1615, 0x1600 }, /* 16 U */
      { 0x1769, 0x1749, 0x1709, 0x1700 }, /* 17 I */
      { 0x186f, 0x184f, 0x180f, 0x1800 }, /* 18 O */
      { 0x1970, 0x1950, 0x1910, 0x1900 }, /* 19 P */
      { 0x1a5b, 0x1a7b, 0x1a1b, 0x1af0 }, /* 1a [{ */
      { 0x1b5d, 0x1b7d, 0x1b1d, 0x1bf0 }, /* 1b ]} */
      { 0x1c0d, 0x1c0d, 0x1c0a,   none }, /* 1c Enter */
      {   none,   none,   none,   none }, /*  1d L Ctrl */
      { 0x1e61, 0x1e41, 0x1e01, 0x1e00 }, /* 1e A */
      { 0x1f73, 0x1f53, 0x1f13, 0x1f00 }, /* 1f S */
      { 0x2064, 0x2044, 0x2004, 0x2000 }, /* 20 D */
      { 0x2166, 0x2146, 0x2106, 0x2100 }, /* 21 F */
      { 0x2267, 0x2247, 0x2207, 0x2200 }, /* 22 G */
      { 0x2368, 0x2348, 0x2308, 0x2300 }, /* 23 H */
      { 0x246a, 0x244a, 0x240a, 0x2400 }, /* 24 J */
      { 0x256b, 0x254b, 0x250b, 0x2500 }, /* 25 K */
      { 0x266c, 0x264c, 0x260c, 0x2600 }, /* 26 L */
      { 0x273b, 0x273a,   none, 0x27f0 }, /* 27 ;: */
      { 0x2827, 0x2822,   none, 0x28f0 }, /* 28 '" */
      { 0x2960, 0x297e,   none, 0x29f0 }, /* 29 "`" "~"  /  29h "`" "~" "ﾑ" "｣" */
      {   none,   none,   none,   none }, /* 2a L shift */
      { 0x2b5c, 0x2b7c, 0x2b1c, 0x2bf0 }, /* 2b "*" "/"  /  2bh "\\" "|" "ｰ" */
      { 0x2c7a, 0x2c5a, 0x2c1a, 0x2c00 }, /* 2c Z */
      { 0x2d78, 0x2d58, 0x2d18, 0x2d00 }, /* 2d X */
      { 0x2e63, 0x2e43, 0x2e03, 0x2e00 }, /* 2e C */
      { 0x2f76, 0x2f56, 0x2f16, 0x2f00 }, /* 2f V */
      { 0x3062, 0x3042, 0x3002, 0x3000 }, /* 30 B */
      { 0x316e, 0x314e, 0x310e, 0x3100 }, /* 31 N */
      { 0x326d, 0x324d, 0x320d, 0x3200 }, /* 32 M */
      { 0x332c, 0x333c,   none, 0x33f0 }, /* 33 ,< */
      { 0x342e, 0x343e,   none, 0x34f0 }, /* 34 .> */
      { 0x352f, 0x353f,   none, 0x35f0 }, /* 35 /? */
      {   none,   none,   none,   none }, /*  36 R Shift */
      { 0x372a, 0x372a, 0x9600, 0x37f0 }, /* 37 * */
      {   none,   none,   none,   none }, /*  38 L Alt */
      { 0x3920, 0x3920, 0x3920, 0x3920 }, /* 39 space */
      {   none,   none,   none,   none }, /*  3a caps lock */
//    { 0x3a00, 0x3a00,   none,   none , 0x3a00, 0x3a00 }, -- 3a Kanji --
      { 0x3b00, 0x5400, 0x5e00, 0x6800 }, /* 3b F1 */
      { 0x3c00, 0x5500, 0x5f00, 0x6900 }, /* 3c F2 */
      { 0x3d00, 0x5600, 0x6000, 0x6a00 }, /* 3d F3 */
      { 0x3e00, 0x5700, 0x6100, 0x6b00 }, /* 3e F4 */
      { 0x3f00, 0x5800, 0x6200, 0x6c00 }, /* 3f F5 */
      { 0x4000, 0x5900, 0x6300, 0x6d00 }, /* 40 F6 */
      { 0x4100, 0x5a00, 0x6400, 0x6e00 }, /* 41 F7 */
      { 0x4200, 0x5b00, 0x6500, 0x6f00 }, /* 42 F8 */
      { 0x4300, 0x5c00, 0x6600, 0x7000 }, /* 43 F9 */
      { 0x4400, 0x5d00, 0x6700, 0x7100 }, /* 44 F10 */
      {   none,   none,   none,   none }, /*  45 Num Lock */
      {   none,   none,   none,   none }, /*  46 Scroll Lock */
      { 0x4700, 0x4737, 0x7700, 0x0007 }, /* 47 7 Home */
      { 0x4800, 0x4838, 0x8d00, 0x0008 }, /* 48 8 UP */
      { 0x4900, 0x4939, 0x8400, 0x0009 }, /* 49 9 PgUp */
      { 0x4a2d, 0x4a2d, 0x8e00, 0x4af0 }, /* 4a - */
      { 0x4b00, 0x4b34, 0x7300, 0x0004 }, /* 4b 4 Left */
      { 0x4cf0, 0x4c35, 0x8f00, 0x0005 }, /* 4c 5 */
      { 0x4d00, 0x4d36, 0x7400, 0x0006 }, /* 4d 6 Right */
      { 0x4e2b, 0x4e2b, 0x9000, 0x4ef0 }, /* 4e + */
      { 0x4f00, 0x4f31, 0x7500, 0x0001 }, /* 4f 1 End */
      { 0x5000, 0x5032, 0x9100, 0x0002 }, /* 50 2 Down */
      { 0x5100, 0x5133, 0x7600, 0x0003 }, /* 51 3 PgDn */
      { 0x5200, 0x5230, 0x9200, 0x0000 }, /* 52 0 Ins */
      { 0x5300, 0x532e, 0x9300,   none }, /* 53 Del */
      {   none,   none,   none,   none },
      {   none,   none,   none,   none },
//	  { 0x565c, 0x567c,   none,   none ,0x565c, 0x567c }, /* 56 (102-key) */
//      normal, shift , ctrl  , alt    ,kana  , kana_shift
      { 0x565c, 0x567c,   none,   none }, /* 56 (102-key), \_ロ| for AX */ //56h \|ﾛ underscore
      { 0x8500, 0x8700, 0x8900, 0x8b00 }, /* 57 F11 */
      { 0x8600, 0x8800, 0x8a00, 0x8c00 },  /* 58 F12 */
      };

bool BIOS_AddKeyToBuffer(uint16_t code) {
    if (mem_readb(BIOS_KEYBOARD_FLAGS2)&8) return true;

    uint16_t start,end,head,tail,ttail;
    start=mem_readw(BIOS_KEYBOARD_BUFFER_START);
    end  =mem_readw(BIOS_KEYBOARD_BUFFER_END);
    head =mem_readw(BIOS_KEYBOARD_BUFFER_HEAD);
    tail =mem_readw(BIOS_KEYBOARD_BUFFER_TAIL);

    ttail=tail+2;
    if (ttail>=end) {
        ttail=start;
    }
    if (ttail==head) return false;

    real_writew(0x40,tail,code);
    mem_writew(BIOS_KEYBOARD_BUFFER_TAIL,ttail);

    return true;
}

static void add_key(uint16_t code) {
    if (code!=0) BIOS_AddKeyToBuffer(code);
}

static bool get_key(uint16_t &code) {
    uint16_t start,end,head,tail,thead;
    start=mem_readw(BIOS_KEYBOARD_BUFFER_START);
    end  =mem_readw(BIOS_KEYBOARD_BUFFER_END);
    head =mem_readw(BIOS_KEYBOARD_BUFFER_HEAD);
    tail =mem_readw(BIOS_KEYBOARD_BUFFER_TAIL);

    if (head==tail) return false;
    thead=head+2;
    if (thead>=end) thead=start;

    mem_writew(BIOS_KEYBOARD_BUFFER_HEAD,thead);
    code = real_readw(0x40,head);

    return true;
}

bool INT16_get_key(uint16_t &code) {
    return get_key(code);
}

static bool check_key(uint16_t &code) {
    uint16_t head,tail;

    head =mem_readw(BIOS_KEYBOARD_BUFFER_HEAD);
    tail =mem_readw(BIOS_KEYBOARD_BUFFER_TAIL);

    if (head==tail) return false;

    code = real_readw(0x40,head);

    return true;
}

bool INT16_peek_key(uint16_t &code) {
    return check_key(code);
}

static void empty_keyboard_buffer() {
    mem_writew(BIOS_KEYBOARD_BUFFER_TAIL, mem_readw(BIOS_KEYBOARD_BUFFER_HEAD));
}

    /*  Flag Byte 1 
        bit 7 =1 INSert active
        bit 6 =1 Caps Lock active
        bit 5 =1 Num Lock active
        bit 4 =1 Scroll Lock active
        bit 3 =1 either Alt pressed
        bit 2 =1 either Ctrl pressed
        bit 1 =1 Left Shift pressed
        bit 0 =1 Right Shift pressed
    */
    /*  Flag Byte 2
        bit 7 =1 INSert pressed
        bit 6 =1 Caps Lock pressed
        bit 5 =1 Num Lock pressed
        bit 4 =1 Scroll Lock pressed
        bit 3 =1 Pause state active
        bit 2 =1 Sys Req pressed
        bit 1 =1 Left Alt pressed
        bit 0 =1 Left Ctrl pressed
    */
    /* 
        Keyboard status byte 3
        bit 7 =1 read-ID in progress
        bit 6 =1 last code read was first of two ID codes
        bit 5 =1 force Num Lock if read-ID and enhanced keyboard
        bit 4 =1 enhanced keyboard installed
        bit 3 =1 Right Alt pressed
        bit 2 =1 Right Ctrl pressed
        bit 1 =1 last code read was E0h
        bit 0 =1 last code read was E1h
    */

void KEYBOARD_SetLEDs(uint8_t bits);
bool ctrlbrk=false;

/* the scancode is in reg_al */
static Bitu IRQ1_Handler(void) {
    Bitu scancode=reg_al;
    uint8_t flags1,flags2,flags3,leds,leds_orig;
    flags1=mem_readb(BIOS_KEYBOARD_FLAGS1);
    flags2=mem_readb(BIOS_KEYBOARD_FLAGS2);
    flags3=mem_readb(BIOS_KEYBOARD_FLAGS3);
    leds  =mem_readb(BIOS_KEYBOARD_LEDS); 
    leds_orig = leds;
//LOG_MSG("key input %d %d %d %d",scancode,flags1,flags2,flags3);
    switch (scancode) {
    /* First the hard ones  */
    case 0xfa:  /* Acknowledge */
        leds |= 0x10;
        break;
    case 0xe1:  /* Extended key special. Only pause uses this */
        flags3 |=0x01;
        break;
    case 0xe0:                      /* Extended key */
        flags3 |=0x02;
        break;
    case 0x1d:                      /* Ctrl Pressed */
        if (!(flags3 &0x01)) {
            flags1 |=0x04;
            if (flags3 &0x02) flags3 |=0x04;
            else flags2 |=0x01;
        }   /* else it's part of the pause scancodes */
        break;
    case 0x9d:                      /* Ctrl Released */
        if (!(flags3 &0x01)) {
            if (flags3 &0x02) flags3 &=~0x04;
            else flags2 &=~0x01;
            if( !( (flags3 &0x04) || (flags2 &0x01) ) ) flags1 &=~0x04;
        }
        break;
    case 0x2a:                      /* Left Shift Pressed */
        flags1 |=0x02;
        break;
    case 0xaa:                      /* Left Shift Released */
        flags1 &=~0x02;
        break;
    case 0x36:                      /* Right Shift Pressed */
        flags1 |=0x01;
        break;
    case 0xb6:                      /* Right Shift Released */
        flags1 &=~0x01;
        break;
    case 0x37:						/* Keypad * or PrtSc Pressed */
        if (!(flags3 & 0x02)) goto normal_key;
        reg_ip += 7; // call int 5
        break;
    case 0xb7:						/* Keypad * or PrtSc Released */
        if (!(flags3 & 0x02)) goto normal_key;
        break;
    case 0x38:                      /* Alt Pressed */
        flags1 |=0x08;
        if (flags3 &0x02) flags3 |=0x08;
        else flags2 |=0x02;
        break;
    case 0xb8:                      /* Alt Released */
        if (flags3 &0x02) flags3 &= ~0x08;
        else flags2 &= ~0x02;
        if( !( (flags3 &0x08) || (flags2 &0x02) ) ) { /* Both alt released */
            flags1 &= ~0x08;
            uint16_t token =mem_readb(BIOS_KEYBOARD_TOKEN);
            if(token != 0){
                add_key(token);
                mem_writeb(BIOS_KEYBOARD_TOKEN,0);
            }
        }
        break;

    case 0x3a:flags2 |=0x40;break;//CAPSLOCK
    case 0xba:flags1 ^=0x40;flags2 &=~0x40;leds ^=0x04;break;
    case 0x45:
        /* if it has E1 prefix or is Ctrl-NumLock on non-enhanced keyboard => Pause */
        if ((flags3 &0x01) || (!(flags3&0x10) && (flags1&0x04))) {
            /* last scancode of pause received; first remove 0xe1-prefix */
            flags3 &=~0x01;
            mem_writeb(BIOS_KEYBOARD_FLAGS3,flags3);
            if ((flags2&8)==0) {
                /* normal pause key, enter loop */
                mem_writeb(BIOS_KEYBOARD_FLAGS2,flags2|8);
                IO_Write(0x20,0x20);
                while (mem_readb(BIOS_KEYBOARD_FLAGS2)&8) CALLBACK_Idle();  // pause loop
                reg_ip+=5;  // skip out 20,20
                return CBRET_NONE;
            }
        } else {
            /* Num Lock */
            flags2 |=0x20;
        }
        break;
    case 0xc5:
        if ((flags3 &0x01) || (!(flags3&0x10) && (flags1&0x04))) {
            /* pause released */
            flags3 &=~0x01;
        } else {
            flags1^=0x20;
            leds^=0x02;
            flags2&=~0x20;
        }
        break;
    case 0x46:                      /* Scroll Lock or Ctrl-Break */
        /* if it has E0 prefix, or is Ctrl-NumLock on non-enhanced keyboard => Break */
        if((flags3&0x02) || (!(flags3&0x10) && (flags1&0x04))) {                /* Ctrl-Break? */
            ctrlbrk=true;
            /* remove 0xe0-prefix */
            flags3 &=~0x02;
            mem_writeb(BIOS_KEYBOARD_FLAGS3,flags3);
            mem_writeb(BIOS_CTRL_BREAK_FLAG,0x80);
            empty_keyboard_buffer();
            /* NTS: Real hardware shows that, at least through INT 16h, CTRL+BREAK injects
             *      scan code word 0x0000 into the keyboard buffer. Upon CTRL+BREAK, 0x0000
             *      appears in the keyboard buffer, which INT 16h AH=1h/AH=11h will signal as
             *      an available scan code, and INT 16h AH=0h/10h will return with ZF=0. */
            BIOS_AddKeyToBuffer(0);
            SegSet16(cs, RealSeg(CALLBACK_RealPointer(irq1_ret_ctrlbreak_callback)));
            reg_ip = RealOff(CALLBACK_RealPointer(irq1_ret_ctrlbreak_callback));
            return CBRET_NONE;
        } else {                                        /* Scroll Lock. */
            flags2 |=0x10;              /* Scroll Lock SDL Seems to do this one fine (so break and make codes) */
        }
        break;
    case 0xc6:
        if((flags3&0x02) || (!(flags3&0x10) && (flags1&0x04))) {                /* Ctrl-Break released? */
            /* nothing to do */
        } else {
            flags1 ^=0x10;flags2 &=~0x10;leds ^=0x01;break;     /* Scroll Lock released */
        }
        break;
    case 0xd2: /* NUMPAD insert, ironically, regular one is handled by 0x52 */
		if (flags3 & BIOS_KEYBOARD_FLAGS3_HIDDEN_E0 || !(flags1 & BIOS_KEYBOARD_FLAGS1_NUMLOCK_ACTIVE))
		{
			flags1 ^= BIOS_KEYBOARD_FLAGS1_INSERT_ACTIVE;
			flags2 &= ~BIOS_KEYBOARD_FLAGS2_INSERT_PRESSED;
		}
	    break; 
    case 0x47:      /* Numpad */
    case 0x48:
    case 0x49:
    case 0x4b:
    case 0x4c:
    case 0x4d:
    case 0x4f:
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53: /* del . Not entirely correct, but works fine */
        if (scancode == 0x53 && !(flags3 & 0x01) && !(flags1 & 0x03) && (flags1 & 0x0c) == 0x0c && ((!(flags3 & 0x10) && (flags3 & 0x0c) == 0x0c) || ((flags3 & 0x10) && (flags2 & 0x03) == 0x03))) { /* Ctrl-Alt-Del? */
            throw int(3);
        }
        if(flags3 &0x02) {  /*extend key. e.g key above arrows or arrows*/
            if(scancode == 0x52) flags2 |=0x80; /* press insert */         
            if(flags1 &0x08) {
                add_key(scan_to_scanascii[scancode].normal+0x5000);
            } else if (flags1 &0x04) {
                add_key((scan_to_scanascii[scancode].control&0xff00)|0xe0);
            } else if( ((flags1 &0x3) != 0) || ((flags1 &0x20) != 0) ) { //Due to |0xe0 results are identical. 
                add_key((scan_to_scanascii[scancode].shift&0xff00)|0xe0);
            } else add_key((scan_to_scanascii[scancode].normal&0xff00)|0xe0);
            break;
        }
        if(flags1 &0x08) {
            uint8_t token = mem_readb(BIOS_KEYBOARD_TOKEN);
            token = token*10 + (uint8_t)(scan_to_scanascii[scancode].alt&0xff);
            mem_writeb(BIOS_KEYBOARD_TOKEN,token);
        } else if (flags1 &0x04) {
            add_key(scan_to_scanascii[scancode].control);
        } else if( ((flags1 &0x3) != 0) ^ ((flags1 &0x20) != 0) ) { //Xor shift and numlock (both means off)
            add_key(scan_to_scanascii[scancode].shift);
        } else add_key(scan_to_scanascii[scancode].normal);
        break;

    default: /* Normal Key */
        //if (scancode==0x2e && !(flags3 & 0x01) && (flags1&0x04))
        //    ctrlbrk=true;
    normal_key:
        uint16_t asciiscan;
        /* Now Handle the releasing of keys and see if they match up for a code */
        /* Handle the actual scancode */
        if (scancode & 0x80) goto irq1_end;
        if (scancode > MAX_SCAN_CODE) goto irq1_end;
        if (flags1 & 0x08) {                    /* Alt is being pressed */
            asciiscan = scan_to_scanascii[scancode].alt;
        } else if (flags1 & 0x04) {                 /* Ctrl is being pressed */
            asciiscan = scan_to_scanascii[scancode].control;
        } else if (flags1 & 0x03) {                 /* Either shift is being pressed */
            asciiscan = scan_to_scanascii[scancode].shift;
        } else {
            asciiscan = scan_to_scanascii[scancode].normal;
        }
        /* cancel shift is letter and capslock active */
        if(flags1&64) {
            if(flags1&3) {
                /*cancel shift */  
                if(((asciiscan&0x00ff) >0x40) && ((asciiscan&0x00ff) <0x5b)) 
                    asciiscan=scan_to_scanascii[scancode].normal; 
            } else {
                /* add shift */
                if(((asciiscan&0x00ff) >0x60) && ((asciiscan&0x00ff) <0x7b)) 
                    asciiscan=scan_to_scanascii[scancode].shift; 
            }
        }
        if (flags3 &0x02) {
            /* extended key (numblock), return and slash need special handling */
            if (scancode==0x1c) {   /* return */
                if (flags1 &0x08) asciiscan=0xa600;
                else asciiscan=(asciiscan&0xff)|0xe000;
            } else if (scancode==0x35) {    /* slash */
                if (flags1 &0x08) asciiscan=0xa400;
                else if (flags1 &0x04) asciiscan=0x9500;
                else asciiscan=0xe02f;
            }
        }
        add_key(asciiscan);
        break;
    }
irq1_end:
    if(scancode !=0xe0) flags3 &=~0x02;                                 //Reset 0xE0 Flag
    mem_writeb(BIOS_KEYBOARD_FLAGS1,flags1);
    if ((scancode&0x80)==0) flags2&=0xf7;
    mem_writeb(BIOS_KEYBOARD_FLAGS2,flags2);
    mem_writeb(BIOS_KEYBOARD_FLAGS3,flags3);
    mem_writeb(BIOS_KEYBOARD_LEDS,leds);

    /* update LEDs on keyboard */
    if (leds_orig != leds) KEYBOARD_SetLEDs(leds);

    return CBRET_NONE;
}

static Bitu IRQ1_CtrlBreakAfterInt1B(void) {
    return CBRET_NONE;
}

/* check whether key combination is enhanced or not,
   translate key if necessary */
static bool IsEnhancedKey(uint16_t &key) {

    /* test for special keys (return and slash on numblock) */
    if ((key>>8)==0xe0) {
        if (((key&0xff)==0x0a) || ((key&0xff)==0x0d)) {
            /* key is return on the numblock */
            key=(key&0xff)|0x1c00;
        } else {
            /* key is slash on the numblock */
            key=(key&0xff)|0x3500;
        }
        /* both keys are not considered enhanced keys */
        return false;
    } else if (((key>>8)>0x84) || (((key&0xff)==0xf0) && (key>>8))) {
        /* key is enhanced key (either scancode part>0x84 or
           specially-marked keyboard combination, low part==0xf0) */
        return true;
    }
    /* convert key if necessary (extended keys) */
    if ((key>>8) && ((key&0xff)==0xe0))  {
        key&=0xff00;
    }
    return false;
}

bool int16_unmask_irq1_on_read = true;
bool int16_ah_01_cf_undoc = true;

static void waitForKey() {
    ++reg_ip; // Skip IRET and repeat the callback after pending interrupts.
    if (CPU_CycleAutoAdjust && CPU_Cycles > 0) {
        CPU_IODelayRemoved += CPU_Cycles;
        CPU_Cycles = 0;
    }
}

Bitu INT16_Handler(void) {
    uint16_t temp=0;
    switch (reg_ah) {
    case 0x00: /* GET KEYSTROKE */
        if (int16_unmask_irq1_on_read)
            PIC_SetIRQMask(1,false); /* unmask keyboard */

        if ((get_key(temp)) && (!IsEnhancedKey(temp))) {
            /* normal key found, return translated key in ax */
            reg_ax=temp;
        } else {
            waitForKey();
        }
        break;
    case 0x10: /* GET KEYSTROKE (enhanced keyboards only) */
        if (int16_unmask_irq1_on_read)
            PIC_SetIRQMask(1,false); /* unmask keyboard */

        if (get_key(temp)) {
            if (((temp&0xff)==0xf0) && (temp>>8)) {
                /* special enhanced key, clear low part before returning key */
                temp&=0xff00;
            }
            reg_ax=temp;
        } else {
            waitForKey();
        }
        break;
    case 0x01: /* CHECK FOR KEYSTROKE */
        // enable interrupt-flag after IRET of this int16
        CALLBACK_SIF(true);
        if (int16_unmask_irq1_on_read)
            PIC_SetIRQMask(1,false); /* unmask keyboard */

        for (;;) {
            if (check_key(temp)) {
                if (!IsEnhancedKey(temp)) {
                    /* normal key, return translated key in ax */
                    CALLBACK_SZF(false);
                    if (int16_ah_01_cf_undoc) CALLBACK_SCF(true);
                    reg_ax=temp;
                    break;
                } else {
                    /* remove enhanced key from buffer and ignore it */
                    get_key(temp);
                }
            } else {
                /* no key available */
                CALLBACK_SZF(true);
                if (int16_ah_01_cf_undoc) CALLBACK_SCF(false);
                break;
            }
//          CALLBACK_Idle();
        }
        break;
    case 0x11: /* CHECK FOR KEYSTROKE (enhanced keyboards only) */
        // enable interrupt-flag after IRET of this int16
        CALLBACK_SIF(true);
        if (int16_unmask_irq1_on_read)
            PIC_SetIRQMask(1,false); /* unmask keyboard */
        if (!check_key(temp)) {
            CALLBACK_SZF(true);
        } else {
            CALLBACK_SZF(false);
            if (((temp&0xff)==0xf0) && (temp>>8)) {
                /* special enhanced key, clear low part before returning key */
                temp&=0xff00;
            }
            reg_ax=temp;
        }
        break;
    case 0x02:  /* GET SHIFT FLAGS */
        reg_al=mem_readb(BIOS_KEYBOARD_FLAGS1);
        break;
    case 0x03:  /* SET TYPEMATIC RATE AND DELAY */
        if (reg_al == 0x00) { // set default delay and rate
            IO_Write(0x60,0xf3);
            IO_Write(0x60,0x20); // 500 msec delay, 30 cps
        } else if (reg_al == 0x05) { // set repeat rate and delay
            IO_Write(0x60,0xf3);
            IO_Write(0x60,(reg_bh&3)<<5|(reg_bl&0x1f));
        } else {
            LOG(LOG_BIOS,LOG_ERROR)("INT16:Unhandled Typematic Rate Call %2X BX=%X",reg_al,reg_bx);
        }
        break;
    case 0x05:  /* STORE KEYSTROKE IN KEYBOARD BUFFER */
        if (BIOS_AddKeyToBuffer(reg_cx)) reg_al=0;
        else reg_al=1;
        break;
    case 0x12: /* GET EXTENDED SHIFT STATES */
        reg_al = mem_readb(BIOS_KEYBOARD_FLAGS1);
        reg_ah = (mem_readb(BIOS_KEYBOARD_FLAGS2)&0x73)   |
                 ((mem_readb(BIOS_KEYBOARD_FLAGS2)&4)<<5) | // SysReq pressed, bit 7
                 (mem_readb(BIOS_KEYBOARD_FLAGS3)&0x0c);    // Right Ctrl/Alt pressed, bits 2,3
        break;
    case 0x55:
        /* Weird call used by some dos apps */
        LOG(LOG_BIOS,LOG_NORMAL)("INT16:55:Word TSR compatible call");
        break;
    default:
        LOG(LOG_BIOS,LOG_ERROR)("INT16:Unhandled call %02X",reg_ah);
        break;

    }

    return CBRET_NONE;
}

/* The INT16h handler manipulates reg_ip and expects it to work
 * based on the layout of the callback. So to allow calling
 * directly we have to save/restore CS:IP and run the DOS
 * machine. */
Bitu INT16_Handler_Wrap(void) {
    Bitu proc;

    proc = CALLBACK_RealPointer(call_int16);
    CALLBACK_RunRealFarInt(proc >> 16/*seg*/,proc & 0xFFFFU/*off*/);
    return 0;
}

static void InitBiosSegment(void) {
    /* Setup the variables for keyboard in the bios data segment */
    mem_writew(BIOS_KEYBOARD_BUFFER_START,0x1e);
    mem_writew(BIOS_KEYBOARD_BUFFER_END,0x3e);
    mem_writew(BIOS_KEYBOARD_BUFFER_HEAD,0x1e);
    mem_writew(BIOS_KEYBOARD_BUFFER_TAIL,0x1e);
    uint8_t flag1 = 0;
    uint8_t leds = 16; /* Ack received */

    mem_writeb(BIOS_KEYBOARD_FLAGS1,flag1);
    mem_writeb(BIOS_KEYBOARD_FLAGS2,0);
    mem_writeb(BIOS_KEYBOARD_FLAGS3,16); /* Enhanced keyboard installed */  
    mem_writeb(BIOS_KEYBOARD_TOKEN,0);
    mem_writeb(BIOS_KEYBOARD_LEDS,leds);
}

void CALLBACK_DeAllocate(Bitu in);

void BIOS_UnsetupKeyboard(void) {
    if (call_int16 != 0) {
        CALLBACK_DeAllocate(call_int16);
        RealSetVec(0x16,0);
        call_int16 = 0;
    }
    if (call_irq1 != 0) {
        CALLBACK_DeAllocate(call_irq1);
        call_irq1 = 0;
    }
    if (irq1_ret_ctrlbreak_callback != 0) {
        CALLBACK_DeAllocate(irq1_ret_ctrlbreak_callback);
        irq1_ret_ctrlbreak_callback = 0;
    }
}

void BIOS_SetupKeyboard(void) {
    BIOS_UnsetupKeyboard();
    /* Init the variables */
    InitBiosSegment();

    /* Allocate/setup a callback for int 0x16 and for standard IRQ 1 handler */
    call_int16=CALLBACK_Allocate(); 
    CALLBACK_Setup(call_int16,&INT16_Handler,CB_INT16,"Keyboard");
    RealSetVec(0x16,CALLBACK_RealPointer(call_int16));
    call_irq1=CALLBACK_Allocate();
    CALLBACK_Setup(call_irq1,&IRQ1_Handler,CB_IRQ1,Real2Phys(BIOS_DEFAULT_IRQ1_LOCATION),"IRQ 1 Keyboard");
    RealSetVec(0x09/*IRQ 1*/,BIOS_DEFAULT_IRQ1_LOCATION);

    irq1_ret_ctrlbreak_callback=CALLBACK_Allocate();
    CALLBACK_Setup(irq1_ret_ctrlbreak_callback,&IRQ1_CtrlBreakAfterInt1B,CB_IRQ1_BREAK,"IRQ 1 Ctrl-Break callback");
    // pseudocode for CB_IRQ1_BREAK:
}
