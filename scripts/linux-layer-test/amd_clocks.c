/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*	Lets AMD's own code, unchanged, calculate the clocks and the timing of two
	screens for the graphics of Renoir (DCN 2.1): dc/dml of Linux 7.3.11, with
	AMD's tables for that chip, which the scripts take out of dcn20_fpu.c. The
	same object runs in the kernel and in a program, so both have to come to the
	same bits.
	Compiled with the headers of distro/display/amd, not with the layer. */


#include "display_mode_lib.h"
#include "display_mode_vba.h"
#include "dcn21/display_mode_vba_21.h"

/* dcn2_1_ip and dcn2_1_soc */
#include "amd_tables.h"

#include "amd_clocks.h"


#define SCREENS	2


/* What r5_dm_services.c has for the driver. Nothing is written here, and what
   AMD's code finds wrong with the numbers does not change them */
void
r5_dc_log(int level, const char* format, ...)
{
}


int
r5_dc_warn(bool condition, const char* file, int line, const char* expression)
{
	return condition;
}


struct calculation {
	struct display_mode_lib lib;
	display_e2e_pipe_params_st screens[SCREENS];
};


unsigned long
amd_clocks_size(void)
{
	return sizeof(struct calculation);
}


/*	60 pictures a second, and scale: how much larger the picture in memory is */
static void
set_screen(display_e2e_pipe_params_st* screen, int number, unsigned int width,
	unsigned int height, unsigned int htotal, unsigned int vtotal, double mhz,
	double scale)
{
	display_pipe_source_params_st* source = &screen->pipe.src;
	display_pipe_dest_params_st* dest = &screen->pipe.dest;
	scaler_ratio_depth_st* ratio = &screen->pipe.scale_ratio_depth;

	source->source_format = dm_444_32;
	source->source_scan = dm_horz;
	source->sw_mode = dm_sw_linear;
	source->macro_tile_size = dm_64k_tile;
	source->gpuvm = true;
	source->viewport_width = source->viewport_width_max = width * scale;
	source->viewport_height = source->viewport_height_max = height * scale;
	source->surface_width_y = source->viewport_width;
	source->surface_height_y = source->viewport_height;
	source->data_pitch = (source->viewport_width + 63) & ~63;
	source->num_cursors = 1;
	source->cur0_src_width = 64;
	source->cur0_bpp = dm_cur_32bit;
	source->hsplit_grp = number;

	dest->hactive = dest->recout_width = dest->full_recout_width = width;
	dest->vactive = dest->recout_height = dest->full_recout_height = height;
	dest->htotal = htotal;
	dest->vtotal = dest->vtotal_min = dest->vtotal_max = vtotal;
	dest->hblank_start = htotal - 48;
	dest->hblank_end = dest->hblank_start - width;
	dest->vblank_start = vtotal - 3;
	dest->vblank_end = dest->vblank_start - height;
	dest->pixel_rate_mhz = mhz;
	dest->otg_inst = number;

	ratio->hscl_ratio = ratio->vscl_ratio = scale;
	ratio->hscl_ratio_c = ratio->vscl_ratio_c = 1;
	ratio->lb_depth = dm_lb_16;
	ratio->scl_enable = scale != 1;
	screen->pipe.scale_taps.htaps = screen->pipe.scale_taps.vtaps
		= scale != 1 ? 4 : 1;
	screen->pipe.scale_taps.htaps_c = screen->pipe.scale_taps.vtaps_c = 1;

	screen->dout.output_type = number == 0 ? dm_edp : dm_dp;
	screen->dout.output_format = dm_444;
	screen->dout.output_bpp = 24;
	screen->dout.output_bpc = 8;
	screen->dout.dp_lanes = 4;
	screen->clks_cfg.refclk_mhz = 48;
}


static unsigned long long
mix(unsigned long long sum, const void* data, unsigned long size)
{
	const unsigned char* bytes = data;

	while (size-- > 0)
		sum = (sum ^ *bytes++) * 0x100000001b3ull;
	return sum;
}


unsigned long long
amd_clocks(void* memory)
{
	struct calculation* all = memory;
	struct display_mode_lib* lib = &all->lib;
	unsigned long long sum = 0xcbf29ce484222325ull;
	unsigned int level;
	double watermarks[3];
	int i;

	memset(all, 0, sizeof(*all));
	lib->ip = dcn2_1_ip;
	lib->soc = dcn2_1_soc;
	/* on a computer Display Core fills these in */
	lib->ip.max_num_otg = 4;
	lib->ip.max_num_dpp = 4;
	lib->project = DML_PROJECT_DCN21;
	lib->funcs.validate = dml21_ModeSupportAndSystemConfigurationFull;
	lib->funcs.recalculate = dml21_recalculate;

	set_screen(&all->screens[0], 0, 1920, 1080, 2080, 1111, 138.65, 1);
	set_screen(&all->screens[1], 1, 2560, 1440, 2720, 1481, 241.5, 1.3);

	level = dml_get_voltage_level(lib, all->screens, SCREENS);
	sum = mix(sum, &level, sizeof(level));
	for (i = 0; i < SCREENS; i++) {
		all->screens[i].clks_cfg.voltage = level;
		all->screens[i].clks_cfg.dcfclk_mhz = lib->soc.clock_limits[2].dcfclk_mhz;
		all->screens[i].clks_cfg.socclk_mhz = lib->soc.clock_limits[2].socclk_mhz;
		all->screens[i].clks_cfg.dppclk_mhz = 400;
		all->screens[i].clks_cfg.dispclk_mhz = 600;
	}
	watermarks[0] = get_wm_urgent(lib, all->screens, SCREENS);
	watermarks[1] = get_wm_stutter_enter_exit(lib, all->screens, SCREENS);
	watermarks[2] = get_wm_dram_clock_change(lib, all->screens, SCREENS);
	sum = mix(sum, watermarks, sizeof(watermarks));
	/* there is no pointer in it, and all of it was 0 */
	return mix(sum, &lib->vba, sizeof(lib->vba));
}


unsigned int
amd_clocks_khz(const void* memory)
{
	const struct calculation* all = memory;

	return all->lib.vba.DISPCLK_calculated * 1000;
}
