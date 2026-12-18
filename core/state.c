/***************************************************************************************
 *  Genesis Plus
 *  Savestate support
 *
 *  Copyright (C) 2007-2021  Eke-Eke (Genesis Plus GX)
 *
 *  Redistribution and use of this code or any derivative works are permitted
 *  provided that the following conditions are met:
 *
 *   - Redistributions may not be sold, nor may they be used in a commercial
 *     product or activity.
 *
 *   - Redistributions that are modified from the original source must include the
 *     complete source code, including the source code for all components used by a
 *     binary built from the modified sources. However, as a special exception, the
 *     source code distributed need not include anything that is normally distributed
 *     (in either source or binary form) with the major components (compiler, kernel,
 *     and so on) of the operating system on which the executable runs, unless that
 *     component itself accompanies the executable.
 *
 *   - Redistributions must reproduce the above copyright notice, this list of
 *     conditions and the following disclaimer in the documentation and/or other
 *     materials provided with the distribution.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 *  AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 *  IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 *  ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 *  LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 *  CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 *  SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 *  CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 *  ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 ****************************************************************************************/

#include "shared.h"
#include "gamepad.h"

int8 fast_savestates = false;
int8 reset_do_not_clear_buffers = false;

/* 'R' 'L' 'X', then the version of the block that follows the state */
#define STATE_EXT_SIGNATURE "RLX\1"

/* 'R' 'L' 'X', then 2: a second block, written after the first, with what the
   first leaves out. A program that reads only the first stops before it. */
#define STATE_EXT2_SIGNATURE "RLX\2"

/* 'R' 'L' 'X', then 3: a third block, written after the second, with what
   the first two leave out. A program that reads only those stops before it. */
#define STATE_EXT3_SIGNATURE "RLX\3"

/* The PSG's stereo setting, from what the state holds. I/O port 6 is the
   PSG's stereo register only on the Game Gear. On a Japanese Master System
   with its FM chip, port 6 holds the audio control register instead, whose
   two low bits at 01 (FM only) or 10 (no sound) switch the PSG off; on a
   Mark III, the FM sound unit switches the PSG off while its own output is
   on. The port writes set the PSG so (memz80.c), and a load gives it the
   same setting. Elsewhere both channels are on. */
static unsigned int psg_panning(void)
{
  if (system_hw == SYSTEM_GG)
  {
    return io_reg[6];
  }

  if (config.ym2413 & 1)
  {
    if ((system_hw & SYSTEM_SMS) && (region_code == REGION_JAPAN_NTSC))
    {
      return ((io_reg[6] + 1) & 0x02) ? 0x00 : 0xFF;
    }

    if (system_hw == SYSTEM_MARKIII)
    {
      return (fm_read(0, 0x02) & 0x01) ? 0x00 : 0xFF;
    }
  }

  return 0xFF;
}

int state_load(unsigned char *state)
{
  int i, bufferptr = 0;

  /* signature check (GENPLUS-GX x.x.x) */
  char version[17];
  load_param(version,16);
  version[16] = 0;
  if (memcmp(version,STATE_VERSION,11))
  {
    return 0;
  }

  /* version check */
  if ((version[11] < 0x31) || (version[13] < 0x37) || (version[15] < 0x35))
  {
    return 0;
  }

  /* reset system */
  reset_do_not_clear_buffers = fast_savestates;
  system_reset();
  reset_do_not_clear_buffers = false;

  /* enable VDP access for TMSS systems */
  for (i=0xc0; i<0xe0; i+=8)
  {
    m68k.memory_map[i].read8    = vdp_read_byte;
    m68k.memory_map[i].read16   = vdp_read_word;
    m68k.memory_map[i].write8   = vdp_write_byte;
    m68k.memory_map[i].write16  = vdp_write_word;
    zbank_memory_map[i].read    = zbank_read_vdp;
    zbank_memory_map[i].write   = zbank_write_vdp;
  }

  /* GENESIS */
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    load_param(work_ram, sizeof(work_ram));
    load_param(zram, sizeof(zram));
    load_param(&zstate, sizeof(zstate));
    load_param(&zbank, sizeof(zbank));
    if (zstate == 3)
    {
      m68k.memory_map[0xa0].read8   = z80_read_byte;
      m68k.memory_map[0xa0].read16  = z80_read_word;
      m68k.memory_map[0xa0].write8  = z80_write_byte;
      m68k.memory_map[0xa0].write16 = z80_write_word;
    }
    else
    {
      m68k.memory_map[0xa0].read8   = m68k_read_bus_8;
      m68k.memory_map[0xa0].read16  = m68k_read_bus_16;
      m68k.memory_map[0xa0].write8  = m68k_unused_8_w;
      m68k.memory_map[0xa0].write16 = m68k_unused_16_w;
    }
  }
  else
  {
    load_param(work_ram, 0x2000);
  }

  /* IO */
  load_param(io_reg, sizeof(io_reg));
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    /* The version register as a reset sets it: bit 5 says that no CD unit
       is attached, so it stays clear on a Mega-CD */
    io_reg[0] = region_code | (config.bios & 1);
    if (system_hw != SYSTEM_MCD)
    {
      io_reg[0] |= 0x20;
    }
  }
  else
  {
    io_reg[0] = 0x80 | (region_code >> 1);
  }

  /* VDP */
  bufferptr += vdp_context_load(&state[bufferptr]);

  /* SOUND */
  bufferptr += sound_context_load(&state[bufferptr]);
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    psg_config(0, config.psg_preamp, 0xff);
  }
  else
  {
    psg_config(0, config.psg_preamp, psg_panning());
  }

  /* 68000 */
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    uint16 tmp16;
    uint32 tmp32;
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D0, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D1, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D2, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D3, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D4, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D5, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D6, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_D7, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A0, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A1, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A2, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A3, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A4, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A5, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A6, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_A7, tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_PC, tmp32);  
    load_param(&tmp16, 2); m68k_set_reg(M68K_REG_SR, tmp16);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_USP,tmp32);
    load_param(&tmp32, 4); m68k_set_reg(M68K_REG_ISP,tmp32);

    load_param(&m68k.cycles, sizeof(m68k.cycles));
    load_param(&m68k.int_level, sizeof(m68k.int_level));
    load_param(&m68k.stopped, sizeof(m68k.stopped));
  }

  /* Z80 */ 
  load_param(&Z80, sizeof(Z80_Regs));
  Z80.irq_callback = z80_irq_callback;

  /* Extra HW */
  if (system_hw == SYSTEM_MCD)
  {
    /* handle case of MD cartridge using or not CD hardware */
    char id[5];
    load_param(id,4);
    id[4] = 0;

    /* check if CD hardware was enabled before attempting to restore */
    if (memcmp(id,"SCD!",4))
    {
       return 0;
    }

    /* CD hardware */
    bufferptr += scd_context_load(&state[bufferptr], version);
  }
  else if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {  
    /* MD cartridge hardware */
    bufferptr += md_cart_context_load(&state[bufferptr]);
  }
  else
  {
    /* MS cartridge hardware */
    bufferptr += sms_cart_context_load(&state[bufferptr]);
    sms_cart_switch(~io_reg[0x0E]);
  }

  /* What the state above leaves out, when the state has the block (a state
     written without it ends here, with zeroes after it) */
  if (!memcmp(&state[bufferptr], STATE_EXT_SIGNATURE, 4))
  {
    bufferptr += 4;
    load_param(&m68k.refresh_cycles, sizeof(m68k.refresh_cycles));
    load_param(&m68k.poll, sizeof(m68k.poll));
    load_param(&s68k.refresh_cycles, sizeof(s68k.refresh_cycles));
    load_param(&s68k.poll, sizeof(s68k.poll));
    bufferptr += gamepad_context_load(&state[bufferptr]);
    bufferptr += sound_buffer_context_load(&state[bufferptr]);
    {
      /* the cartridge's save memory, when the state carries it: a game
         that also works in that memory finds it as it was at the save */
      uint8 has_sram;
      load_param(&has_sram, sizeof(has_sram));
      if (has_sram)
      {
        if (sram.on && sram.sram)
        {
          memcpy(sram.sram, &state[bufferptr], 0x10000);
        }
        bufferptr += 0x10000;
      }
    }

    /* The second block, when the state has it. A state written without it
       ends after the first block, and leaves the PAUSE button as it is. */
    if (!memcmp(&state[bufferptr], STATE_EXT2_SIGNATURE, 4))
    {
      bufferptr += 4;
      bufferptr += pause_button_context_load(&state[bufferptr]);

      /* The third block, when the state has it. A state written without
         it ends after the second block, and leaves the latched counters
         as the reset before the load set them. */
      if (!memcmp(&state[bufferptr], STATE_EXT3_SIGNATURE, 4))
      {
        bufferptr += 4;
        load_param(&hvc_latch, sizeof(hvc_latch));
      }
    }
  }

  return bufferptr;
}

int state_save(unsigned char *state)
{
  /* buffer size */
  int bufferptr = 0;

  /* version string */
  char version[16];
  memcpy(version,STATE_VERSION,16);
  save_param(version, 16);

  /* GENESIS */
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    save_param(work_ram, sizeof(work_ram));
    save_param(zram, sizeof(zram));
    save_param(&zstate, sizeof(zstate));
    save_param(&zbank, sizeof(zbank));
  }
  else
  {
    save_param(work_ram, 0x2000);
  }

  /* IO */
  save_param(io_reg, sizeof(io_reg));

  /* VDP */
  bufferptr += vdp_context_save(&state[bufferptr]);

  /* SOUND */
  bufferptr += sound_context_save(&state[bufferptr]);

  /* 68000 */ 
  if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    uint16 tmp16;
    uint32 tmp32;
    tmp32 = m68k_get_reg(M68K_REG_D0);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D1);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D2);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D3);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D4);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D5);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D6);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_D7);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A0);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A1);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A2);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A3);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A4);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A5);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A6);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_A7);  save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_PC);  save_param(&tmp32, 4);
    tmp16 = m68k_get_reg(M68K_REG_SR);  save_param(&tmp16, 2); 
    tmp32 = m68k_get_reg(M68K_REG_USP); save_param(&tmp32, 4);
    tmp32 = m68k_get_reg(M68K_REG_ISP); save_param(&tmp32, 4);

    save_param(&m68k.cycles, sizeof(m68k.cycles));
    save_param(&m68k.int_level, sizeof(m68k.int_level));
    save_param(&m68k.stopped, sizeof(m68k.stopped));
  }

  /* Z80 */ 
  save_param(&Z80, sizeof(Z80_Regs));

  /* External HW */
  if (system_hw == SYSTEM_MCD)
  {
    /* CD hardware ID flag */
    char id[4];
    memcpy(id,"SCD!",4);
    save_param(id, 4);

    /* CD hardware */
    bufferptr += scd_context_save(&state[bufferptr]);
  }
  else if ((system_hw & SYSTEM_PBC) == SYSTEM_MD)
  {
    /* MD cartridge hardware */
    bufferptr += md_cart_context_save(&state[bufferptr]);
  }
  else
  {
    /* MS cartridge hardware */
    bufferptr += sms_cart_context_save(&state[bufferptr]);
  }

  /* What the state above leaves out, in a block of its own after it, so the
     layout before it stays as it was: the 68000 bus refresh counters, which a
     load would otherwise restart and the frames after it would then run a few
     cycles off; the polling detection; where each control pad is in its
     six-button sequence; the sound buffers and until when the FM chip
     answers "busy"; and the cartridge's save memory */
  save_param(STATE_EXT_SIGNATURE, 4);
  save_param(&m68k.refresh_cycles, sizeof(m68k.refresh_cycles));
  save_param(&m68k.poll, sizeof(m68k.poll));
  save_param(&s68k.refresh_cycles, sizeof(s68k.refresh_cycles));
  save_param(&s68k.poll, sizeof(s68k.poll));
  bufferptr += gamepad_context_save(&state[bufferptr]);
  bufferptr += sound_buffer_context_save(&state[bufferptr]);
  {
    /* the cartridge's save memory, in every state: some games work in it
       while they play (Shining Force Gaiden writes it every frame), and a
       state loaded with the memory of another moment restarts them; a frame
       run on a wrong guess may write it too, and a load takes that back */
    uint8 has_sram = (sram.on && sram.sram) ? 1 : 0;
    save_param(&has_sram, sizeof(has_sram));
    if (has_sram)
    {
      save_param(sram.sram, 0x10000);
    }
  }

  /* The second block, after the first, so that a program that reads only the
     first still loads this state: the PAUSE button as the last frame left it */
  save_param(STATE_EXT2_SIGNATURE, 4);
  bufferptr += pause_button_context_save(&state[bufferptr]);

  /* The third block, after the second: the counter value the video chip
     latched. On the Master System and the Game Gear the chip latches its
     H counter when a controller port's TH pin goes high, and a read of
     the H counter returns that value until the next latch; the reset a
     load begins with would otherwise put back its power-on value. */
  save_param(STATE_EXT3_SIGNATURE, 4);
  save_param(&hvc_latch, sizeof(hvc_latch));

  /* return total size */
  return bufferptr;
}
