/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: the parts of AMD Display Core for other GPU generations
 * than DCN 2.1. Display Core refers to them from its tables of all
 * generations; R5 builds only DCN 2.1 (sources-dcn21.txt), so these names
 * stand in. None of them is called on DCN 2.1; if one is, the engine stops
 * with its name in the log instead of running code that is not there.
 *
 * Generated from the link of the DCN 2.1 sources (gen-other-asic-stubs.py).
 */
#include <stdio.h>
#include <stdlib.h>

static void
r5_dc_other_asic(const char *name)
{
	fprintf(stderr, "r5 display: %s is for another GPU generation\n", name);
	abort();
}

char dmub_srv_dcn301_regs[4096];
char dmub_srv_dcn302_regs[4096];
char dmub_srv_dcn303_regs[4096];
char dmub_srv_dcn30_regs[4096];
char dmub_srv_dcn314_regs[4096];
char dmub_srv_dcn315_regs[4096];
char dmub_srv_dcn316_regs[4096];
char dmub_srv_dcn31_regs[4096];
char dmub_srv_dcn401_regs[4096];

void dal_cmd_tbl_helper_dce80_get_table(void);
void dal_cmd_tbl_helper_dce80_get_table(void) { r5_dc_other_asic("dal_cmd_tbl_helper_dce80_get_table"); }
void dal_hw_factory_dce120_init(void);
void dal_hw_factory_dce120_init(void) { r5_dc_other_asic("dal_hw_factory_dce120_init"); }
void dal_hw_factory_dce80_init(void);
void dal_hw_factory_dce80_init(void) { r5_dc_other_asic("dal_hw_factory_dce80_init"); }
void dal_hw_factory_dcn30_init(void);
void dal_hw_factory_dcn30_init(void) { r5_dc_other_asic("dal_hw_factory_dcn30_init"); }
void dal_hw_factory_dcn315_init(void);
void dal_hw_factory_dcn315_init(void) { r5_dc_other_asic("dal_hw_factory_dcn315_init"); }
void dal_hw_factory_dcn32_init(void);
void dal_hw_factory_dcn32_init(void) { r5_dc_other_asic("dal_hw_factory_dcn32_init"); }
void dal_hw_factory_dcn401_init(void);
void dal_hw_factory_dcn401_init(void) { r5_dc_other_asic("dal_hw_factory_dcn401_init"); }
void dal_hw_factory_dcn42_init(void);
void dal_hw_factory_dcn42_init(void) { r5_dc_other_asic("dal_hw_factory_dcn42_init"); }
void dal_hw_factory_dcn42b_init(void);
void dal_hw_factory_dcn42b_init(void) { r5_dc_other_asic("dal_hw_factory_dcn42b_init"); }
void dal_hw_translate_dce120_init(void);
void dal_hw_translate_dce120_init(void) { r5_dc_other_asic("dal_hw_translate_dce120_init"); }
void dal_hw_translate_dce80_init(void);
void dal_hw_translate_dce80_init(void) { r5_dc_other_asic("dal_hw_translate_dce80_init"); }
void dal_hw_translate_dcn30_init(void);
void dal_hw_translate_dcn30_init(void) { r5_dc_other_asic("dal_hw_translate_dcn30_init"); }
void dal_hw_translate_dcn315_init(void);
void dal_hw_translate_dcn315_init(void) { r5_dc_other_asic("dal_hw_translate_dcn315_init"); }
void dal_hw_translate_dcn32_init(void);
void dal_hw_translate_dcn32_init(void) { r5_dc_other_asic("dal_hw_translate_dcn32_init"); }
void dal_hw_translate_dcn401_init(void);
void dal_hw_translate_dcn401_init(void) { r5_dc_other_asic("dal_hw_translate_dcn401_init"); }
void dal_hw_translate_dcn42_init(void);
void dal_hw_translate_dcn42_init(void) { r5_dc_other_asic("dal_hw_translate_dcn42_init"); }
void dal_hw_translate_dcn42b_init(void);
void dal_hw_translate_dcn42b_init(void) { r5_dc_other_asic("dal_hw_translate_dcn42b_init"); }
void dce100_create_resource_pool(void);
void dce100_create_resource_pool(void) { r5_dc_other_asic("dce100_create_resource_pool"); }
void dce100_validate_plane(void);
void dce100_validate_plane(void) { r5_dc_other_asic("dce100_validate_plane"); }
void dce110_create_resource_pool(void);
void dce110_create_resource_pool(void) { r5_dc_other_asic("dce110_create_resource_pool"); }
void dce110_find_first_free_match_stream_enc_for_link(void);
void dce110_find_first_free_match_stream_enc_for_link(void) { r5_dc_other_asic("dce110_find_first_free_match_stream_enc_for_link"); }
void dce110_resource_build_pipe_hw_param(void);
void dce110_resource_build_pipe_hw_param(void) { r5_dc_other_asic("dce110_resource_build_pipe_hw_param"); }
void dce110_timing_generator_construct(void);
void dce110_timing_generator_construct(void) { r5_dc_other_asic("dce110_timing_generator_construct"); }
void dce120_clk_mgr_construct(void);
void dce120_clk_mgr_construct(void) { r5_dc_other_asic("dce120_clk_mgr_construct"); }
void dce120_create_resource_pool(void);
void dce120_create_resource_pool(void) { r5_dc_other_asic("dce120_create_resource_pool"); }
void dce121_clk_mgr_construct(void);
void dce121_clk_mgr_construct(void) { r5_dc_other_asic("dce121_clk_mgr_construct"); }
void dce80_create_resource_pool(void);
void dce80_create_resource_pool(void) { r5_dc_other_asic("dce80_create_resource_pool"); }
void dce81_create_resource_pool(void);
void dce81_create_resource_pool(void) { r5_dc_other_asic("dce81_create_resource_pool"); }
void dce83_create_resource_pool(void);
void dce83_create_resource_pool(void) { r5_dc_other_asic("dce83_create_resource_pool"); }
void dcn201_clk_mgr_construct(void);
void dcn201_clk_mgr_construct(void) { r5_dc_other_asic("dcn201_clk_mgr_construct"); }
void dcn201_create_resource_pool(void);
void dcn201_create_resource_pool(void) { r5_dc_other_asic("dcn201_create_resource_pool"); }
void dcn301_create_resource_pool(void);
void dcn301_create_resource_pool(void) { r5_dc_other_asic("dcn301_create_resource_pool"); }
void dcn302_create_resource_pool(void);
void dcn302_create_resource_pool(void) { r5_dc_other_asic("dcn302_create_resource_pool"); }
void dcn303_create_resource_pool(void);
void dcn303_create_resource_pool(void) { r5_dc_other_asic("dcn303_create_resource_pool"); }
void dcn30_create_resource_pool(void);
void dcn30_create_resource_pool(void) { r5_dc_other_asic("dcn30_create_resource_pool"); }
void dcn314_clk_mgr_construct(void);
void dcn314_clk_mgr_construct(void) { r5_dc_other_asic("dcn314_clk_mgr_construct"); }
void dcn314_clk_mgr_destroy(void);
void dcn314_clk_mgr_destroy(void) { r5_dc_other_asic("dcn314_clk_mgr_destroy"); }
void dcn314_create_resource_pool(void);
void dcn314_create_resource_pool(void) { r5_dc_other_asic("dcn314_create_resource_pool"); }
void dcn315_clk_mgr_construct(void);
void dcn315_clk_mgr_construct(void) { r5_dc_other_asic("dcn315_clk_mgr_construct"); }
void dcn315_clk_mgr_destroy(void);
void dcn315_clk_mgr_destroy(void) { r5_dc_other_asic("dcn315_clk_mgr_destroy"); }
void dcn315_create_resource_pool(void);
void dcn315_create_resource_pool(void) { r5_dc_other_asic("dcn315_create_resource_pool"); }
void dcn316_clk_mgr_construct(void);
void dcn316_clk_mgr_construct(void) { r5_dc_other_asic("dcn316_clk_mgr_construct"); }
void dcn316_clk_mgr_destroy(void);
void dcn316_clk_mgr_destroy(void) { r5_dc_other_asic("dcn316_clk_mgr_destroy"); }
void dcn316_create_resource_pool(void);
void dcn316_create_resource_pool(void) { r5_dc_other_asic("dcn316_create_resource_pool"); }
void dcn31_clk_mgr_construct(void);
void dcn31_clk_mgr_construct(void) { r5_dc_other_asic("dcn31_clk_mgr_construct"); }
void dcn31_clk_mgr_destroy(void);
void dcn31_clk_mgr_destroy(void) { r5_dc_other_asic("dcn31_clk_mgr_destroy"); }
void dcn31_create_resource_pool(void);
void dcn31_create_resource_pool(void) { r5_dc_other_asic("dcn31_create_resource_pool"); }
void dcn321_create_resource_pool(void);
void dcn321_create_resource_pool(void) { r5_dc_other_asic("dcn321_create_resource_pool"); }
void dcn32_clk_mgr_construct(void);
void dcn32_clk_mgr_construct(void) { r5_dc_other_asic("dcn32_clk_mgr_construct"); }
void dcn32_clk_mgr_destroy(void);
void dcn32_clk_mgr_destroy(void) { r5_dc_other_asic("dcn32_clk_mgr_destroy"); }
void dcn32_create_resource_pool(void);
void dcn32_create_resource_pool(void) { r5_dc_other_asic("dcn32_create_resource_pool"); }
void dcn351_clk_mgr_construct(void);
void dcn351_clk_mgr_construct(void) { r5_dc_other_asic("dcn351_clk_mgr_construct"); }
void dcn351_create_resource_pool(void);
void dcn351_create_resource_pool(void) { r5_dc_other_asic("dcn351_create_resource_pool"); }
void dcn35_clk_mgr_construct(void);
void dcn35_clk_mgr_construct(void) { r5_dc_other_asic("dcn35_clk_mgr_construct"); }
void dcn35_clk_mgr_destroy(void);
void dcn35_clk_mgr_destroy(void) { r5_dc_other_asic("dcn35_clk_mgr_destroy"); }
void dcn35_create_resource_pool(void);
void dcn35_create_resource_pool(void) { r5_dc_other_asic("dcn35_create_resource_pool"); }
void dcn36_create_resource_pool(void);
void dcn36_create_resource_pool(void) { r5_dc_other_asic("dcn36_create_resource_pool"); }
void dcn3_clk_mgr_construct(void);
void dcn3_clk_mgr_construct(void) { r5_dc_other_asic("dcn3_clk_mgr_construct"); }
void dcn3_clk_mgr_destroy(void);
void dcn3_clk_mgr_destroy(void) { r5_dc_other_asic("dcn3_clk_mgr_destroy"); }
void dcn401_clk_mgr_construct(void);
void dcn401_clk_mgr_construct(void) { r5_dc_other_asic("dcn401_clk_mgr_construct"); }
void dcn401_clk_mgr_destroy(void);
void dcn401_clk_mgr_destroy(void) { r5_dc_other_asic("dcn401_clk_mgr_destroy"); }
void dcn401_construct_soc_and_ip_translator(void);
void dcn401_construct_soc_and_ip_translator(void) { r5_dc_other_asic("dcn401_construct_soc_and_ip_translator"); }
void dcn401_create_resource_pool(void);
void dcn401_create_resource_pool(void) { r5_dc_other_asic("dcn401_create_resource_pool"); }
void dcn42_clk_mgr_construct(void);
void dcn42_clk_mgr_construct(void) { r5_dc_other_asic("dcn42_clk_mgr_construct"); }
void dcn42_clk_mgr_destroy(void);
void dcn42_clk_mgr_destroy(void) { r5_dc_other_asic("dcn42_clk_mgr_destroy"); }
void dcn42_construct_soc_and_ip_translator(void);
void dcn42_construct_soc_and_ip_translator(void) { r5_dc_other_asic("dcn42_construct_soc_and_ip_translator"); }
void dcn42_create_resource_pool(void);
void dcn42_create_resource_pool(void) { r5_dc_other_asic("dcn42_create_resource_pool"); }
void dcn42b_clk_mgr_construct(void);
void dcn42b_clk_mgr_construct(void) { r5_dc_other_asic("dcn42b_clk_mgr_construct"); }
void dcn42b_create_resource_pool(void);
void dcn42b_create_resource_pool(void) { r5_dc_other_asic("dcn42b_create_resource_pool"); }
void dml2_create(void);
void dml2_create(void) { r5_dc_other_asic("dml2_create"); }
void dml30_ModeSupportAndSystemConfigurationFull(void);
void dml30_ModeSupportAndSystemConfigurationFull(void) { r5_dc_other_asic("dml30_ModeSupportAndSystemConfigurationFull"); }
void dml30_recalculate(void);
void dml30_recalculate(void) { r5_dc_other_asic("dml30_recalculate"); }
void dml30_rq_dlg_get_dlg_reg(void);
void dml30_rq_dlg_get_dlg_reg(void) { r5_dc_other_asic("dml30_rq_dlg_get_dlg_reg"); }
void dml30_rq_dlg_get_rq_reg(void);
void dml30_rq_dlg_get_rq_reg(void) { r5_dc_other_asic("dml30_rq_dlg_get_rq_reg"); }
void dml314_ModeSupportAndSystemConfigurationFull(void);
void dml314_ModeSupportAndSystemConfigurationFull(void) { r5_dc_other_asic("dml314_ModeSupportAndSystemConfigurationFull"); }
void dml314_recalculate(void);
void dml314_recalculate(void) { r5_dc_other_asic("dml314_recalculate"); }
void dml314_rq_dlg_get_dlg_reg(void);
void dml314_rq_dlg_get_dlg_reg(void) { r5_dc_other_asic("dml314_rq_dlg_get_dlg_reg"); }
void dml314_rq_dlg_get_rq_reg(void);
void dml314_rq_dlg_get_rq_reg(void) { r5_dc_other_asic("dml314_rq_dlg_get_rq_reg"); }
void dml31_ModeSupportAndSystemConfigurationFull(void);
void dml31_ModeSupportAndSystemConfigurationFull(void) { r5_dc_other_asic("dml31_ModeSupportAndSystemConfigurationFull"); }
void dml31_recalculate(void);
void dml31_recalculate(void) { r5_dc_other_asic("dml31_recalculate"); }
void dml31_rq_dlg_get_dlg_reg(void);
void dml31_rq_dlg_get_dlg_reg(void) { r5_dc_other_asic("dml31_rq_dlg_get_dlg_reg"); }
void dml31_rq_dlg_get_rq_reg(void);
void dml31_rq_dlg_get_rq_reg(void) { r5_dc_other_asic("dml31_rq_dlg_get_rq_reg"); }
void dml32_ModeSupportAndSystemConfigurationFull(void);
void dml32_ModeSupportAndSystemConfigurationFull(void) { r5_dc_other_asic("dml32_ModeSupportAndSystemConfigurationFull"); }
void dml32_recalculate(void);
void dml32_recalculate(void) { r5_dc_other_asic("dml32_recalculate"); }
void dml32_rq_dlg_get_dlg_reg(void);
void dml32_rq_dlg_get_dlg_reg(void) { r5_dc_other_asic("dml32_rq_dlg_get_dlg_reg"); }
void dml32_rq_dlg_get_rq_reg(void);
void dml32_rq_dlg_get_rq_reg(void) { r5_dc_other_asic("dml32_rq_dlg_get_rq_reg"); }
void dmub_dcn30_backdoor_load(void);
void dmub_dcn30_backdoor_load(void) { r5_dc_other_asic("dmub_dcn30_backdoor_load"); }
void dmub_dcn30_setup_windows(void);
void dmub_dcn30_setup_windows(void) { r5_dc_other_asic("dmub_dcn30_setup_windows"); }
void dmub_dcn314_is_psrsu_supported(void);
void dmub_dcn314_is_psrsu_supported(void) { r5_dc_other_asic("dmub_dcn314_is_psrsu_supported"); }
void dmub_dcn31_backdoor_load(void);
void dmub_dcn31_backdoor_load(void) { r5_dc_other_asic("dmub_dcn31_backdoor_load"); }
void dmub_dcn31_enable_dmub_boot_options(void);
void dmub_dcn31_enable_dmub_boot_options(void) { r5_dc_other_asic("dmub_dcn31_enable_dmub_boot_options"); }
void dmub_dcn31_get_current_time(void);
void dmub_dcn31_get_current_time(void) { r5_dc_other_asic("dmub_dcn31_get_current_time"); }
void dmub_dcn31_get_diagnostic_data(void);
void dmub_dcn31_get_diagnostic_data(void) { r5_dc_other_asic("dmub_dcn31_get_diagnostic_data"); }
void dmub_dcn31_get_fw_boot_option(void);
void dmub_dcn31_get_fw_boot_option(void) { r5_dc_other_asic("dmub_dcn31_get_fw_boot_option"); }
void dmub_dcn31_get_fw_boot_status(void);
void dmub_dcn31_get_fw_boot_status(void) { r5_dc_other_asic("dmub_dcn31_get_fw_boot_status"); }
void dmub_dcn31_get_gpint_dataout(void);
void dmub_dcn31_get_gpint_dataout(void) { r5_dc_other_asic("dmub_dcn31_get_gpint_dataout"); }
void dmub_dcn31_get_gpint_response(void);
void dmub_dcn31_get_gpint_response(void) { r5_dc_other_asic("dmub_dcn31_get_gpint_response"); }
void dmub_dcn31_get_inbox1_rptr(void);
void dmub_dcn31_get_inbox1_rptr(void) { r5_dc_other_asic("dmub_dcn31_get_inbox1_rptr"); }
void dmub_dcn31_get_inbox1_wptr(void);
void dmub_dcn31_get_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn31_get_inbox1_wptr"); }
void dmub_dcn31_get_outbox0_wptr(void);
void dmub_dcn31_get_outbox0_wptr(void) { r5_dc_other_asic("dmub_dcn31_get_outbox0_wptr"); }
void dmub_dcn31_get_outbox1_wptr(void);
void dmub_dcn31_get_outbox1_wptr(void) { r5_dc_other_asic("dmub_dcn31_get_outbox1_wptr"); }
void dmub_dcn31_is_gpint_acked(void);
void dmub_dcn31_is_gpint_acked(void) { r5_dc_other_asic("dmub_dcn31_is_gpint_acked"); }
void dmub_dcn31_is_hw_init(void);
void dmub_dcn31_is_hw_init(void) { r5_dc_other_asic("dmub_dcn31_is_hw_init"); }
void dmub_dcn31_is_psrsu_supported(void);
void dmub_dcn31_is_psrsu_supported(void) { r5_dc_other_asic("dmub_dcn31_is_psrsu_supported"); }
void dmub_dcn31_is_supported(void);
void dmub_dcn31_is_supported(void) { r5_dc_other_asic("dmub_dcn31_is_supported"); }
void dmub_dcn31_reset(void);
void dmub_dcn31_reset(void) { r5_dc_other_asic("dmub_dcn31_reset"); }
void dmub_dcn31_reset_release(void);
void dmub_dcn31_reset_release(void) { r5_dc_other_asic("dmub_dcn31_reset_release"); }
void dmub_dcn31_set_gpint(void);
void dmub_dcn31_set_gpint(void) { r5_dc_other_asic("dmub_dcn31_set_gpint"); }
void dmub_dcn31_set_inbox1_wptr(void);
void dmub_dcn31_set_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn31_set_inbox1_wptr"); }
void dmub_dcn31_set_outbox0_rptr(void);
void dmub_dcn31_set_outbox0_rptr(void) { r5_dc_other_asic("dmub_dcn31_set_outbox0_rptr"); }
void dmub_dcn31_set_outbox1_rptr(void);
void dmub_dcn31_set_outbox1_rptr(void) { r5_dc_other_asic("dmub_dcn31_set_outbox1_rptr"); }
void dmub_dcn31_setup_mailbox(void);
void dmub_dcn31_setup_mailbox(void) { r5_dc_other_asic("dmub_dcn31_setup_mailbox"); }
void dmub_dcn31_setup_out_mailbox(void);
void dmub_dcn31_setup_out_mailbox(void) { r5_dc_other_asic("dmub_dcn31_setup_out_mailbox"); }
void dmub_dcn31_setup_outbox0(void);
void dmub_dcn31_setup_outbox0(void) { r5_dc_other_asic("dmub_dcn31_setup_outbox0"); }
void dmub_dcn31_setup_windows(void);
void dmub_dcn31_setup_windows(void) { r5_dc_other_asic("dmub_dcn31_setup_windows"); }
void dmub_dcn31_should_detect(void);
void dmub_dcn31_should_detect(void) { r5_dc_other_asic("dmub_dcn31_should_detect"); }
void dmub_dcn31_skip_dmub_panel_power_sequence(void);
void dmub_dcn31_skip_dmub_panel_power_sequence(void) { r5_dc_other_asic("dmub_dcn31_skip_dmub_panel_power_sequence"); }
void dmub_dcn32_backdoor_load(void);
void dmub_dcn32_backdoor_load(void) { r5_dc_other_asic("dmub_dcn32_backdoor_load"); }
void dmub_dcn32_backdoor_load_zfb_mode(void);
void dmub_dcn32_backdoor_load_zfb_mode(void) { r5_dc_other_asic("dmub_dcn32_backdoor_load_zfb_mode"); }
void dmub_dcn32_clear_inbox0_ack_register(void);
void dmub_dcn32_clear_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn32_clear_inbox0_ack_register"); }
void dmub_dcn32_configure_dmub_in_system_memory(void);
void dmub_dcn32_configure_dmub_in_system_memory(void) { r5_dc_other_asic("dmub_dcn32_configure_dmub_in_system_memory"); }
void dmub_dcn32_enable_dmub_boot_options(void);
void dmub_dcn32_enable_dmub_boot_options(void) { r5_dc_other_asic("dmub_dcn32_enable_dmub_boot_options"); }
void dmub_dcn32_get_current_time(void);
void dmub_dcn32_get_current_time(void) { r5_dc_other_asic("dmub_dcn32_get_current_time"); }
void dmub_dcn32_get_diagnostic_data(void);
void dmub_dcn32_get_diagnostic_data(void) { r5_dc_other_asic("dmub_dcn32_get_diagnostic_data"); }
void dmub_dcn32_get_fw_boot_status(void);
void dmub_dcn32_get_fw_boot_status(void) { r5_dc_other_asic("dmub_dcn32_get_fw_boot_status"); }
void dmub_dcn32_get_gpint_dataout(void);
void dmub_dcn32_get_gpint_dataout(void) { r5_dc_other_asic("dmub_dcn32_get_gpint_dataout"); }
void dmub_dcn32_get_gpint_response(void);
void dmub_dcn32_get_gpint_response(void) { r5_dc_other_asic("dmub_dcn32_get_gpint_response"); }
void dmub_dcn32_get_inbox1_rptr(void);
void dmub_dcn32_get_inbox1_rptr(void) { r5_dc_other_asic("dmub_dcn32_get_inbox1_rptr"); }
void dmub_dcn32_get_inbox1_wptr(void);
void dmub_dcn32_get_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn32_get_inbox1_wptr"); }
void dmub_dcn32_get_outbox0_wptr(void);
void dmub_dcn32_get_outbox0_wptr(void) { r5_dc_other_asic("dmub_dcn32_get_outbox0_wptr"); }
void dmub_dcn32_get_outbox1_wptr(void);
void dmub_dcn32_get_outbox1_wptr(void) { r5_dc_other_asic("dmub_dcn32_get_outbox1_wptr"); }
void dmub_dcn32_is_gpint_acked(void);
void dmub_dcn32_is_gpint_acked(void) { r5_dc_other_asic("dmub_dcn32_is_gpint_acked"); }
void dmub_dcn32_is_hw_init(void);
void dmub_dcn32_is_hw_init(void) { r5_dc_other_asic("dmub_dcn32_is_hw_init"); }
void dmub_dcn32_is_supported(void);
void dmub_dcn32_is_supported(void) { r5_dc_other_asic("dmub_dcn32_is_supported"); }
void dmub_dcn32_read_inbox0_ack_register(void);
void dmub_dcn32_read_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn32_read_inbox0_ack_register"); }
void dmub_dcn32_reset(void);
void dmub_dcn32_reset(void) { r5_dc_other_asic("dmub_dcn32_reset"); }
void dmub_dcn32_reset_release(void);
void dmub_dcn32_reset_release(void) { r5_dc_other_asic("dmub_dcn32_reset_release"); }
void dmub_dcn32_save_surf_addr(void);
void dmub_dcn32_save_surf_addr(void) { r5_dc_other_asic("dmub_dcn32_save_surf_addr"); }
void dmub_dcn32_send_inbox0_cmd(void);
void dmub_dcn32_send_inbox0_cmd(void) { r5_dc_other_asic("dmub_dcn32_send_inbox0_cmd"); }
void dmub_dcn32_set_gpint(void);
void dmub_dcn32_set_gpint(void) { r5_dc_other_asic("dmub_dcn32_set_gpint"); }
void dmub_dcn32_set_inbox1_wptr(void);
void dmub_dcn32_set_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn32_set_inbox1_wptr"); }
void dmub_dcn32_set_outbox0_rptr(void);
void dmub_dcn32_set_outbox0_rptr(void) { r5_dc_other_asic("dmub_dcn32_set_outbox0_rptr"); }
void dmub_dcn32_set_outbox1_rptr(void);
void dmub_dcn32_set_outbox1_rptr(void) { r5_dc_other_asic("dmub_dcn32_set_outbox1_rptr"); }
void dmub_dcn32_setup_mailbox(void);
void dmub_dcn32_setup_mailbox(void) { r5_dc_other_asic("dmub_dcn32_setup_mailbox"); }
void dmub_dcn32_setup_out_mailbox(void);
void dmub_dcn32_setup_out_mailbox(void) { r5_dc_other_asic("dmub_dcn32_setup_out_mailbox"); }
void dmub_dcn32_setup_outbox0(void);
void dmub_dcn32_setup_outbox0(void) { r5_dc_other_asic("dmub_dcn32_setup_outbox0"); }
void dmub_dcn32_setup_windows(void);
void dmub_dcn32_setup_windows(void) { r5_dc_other_asic("dmub_dcn32_setup_windows"); }
void dmub_dcn32_skip_dmub_panel_power_sequence(void);
void dmub_dcn32_skip_dmub_panel_power_sequence(void) { r5_dc_other_asic("dmub_dcn32_skip_dmub_panel_power_sequence"); }
void dmub_dcn35_backdoor_load(void);
void dmub_dcn35_backdoor_load(void) { r5_dc_other_asic("dmub_dcn35_backdoor_load"); }
void dmub_dcn35_backdoor_load_zfb_mode(void);
void dmub_dcn35_backdoor_load_zfb_mode(void) { r5_dc_other_asic("dmub_dcn35_backdoor_load_zfb_mode"); }
void dmub_dcn35_clear_inbox0_ack_register(void);
void dmub_dcn35_clear_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn35_clear_inbox0_ack_register"); }
void dmub_dcn35_configure_dmub_in_system_memory(void);
void dmub_dcn35_configure_dmub_in_system_memory(void) { r5_dc_other_asic("dmub_dcn35_configure_dmub_in_system_memory"); }
void dmub_dcn35_enable_dmub_boot_options(void);
void dmub_dcn35_enable_dmub_boot_options(void) { r5_dc_other_asic("dmub_dcn35_enable_dmub_boot_options"); }
void dmub_dcn35_get_current_time(void);
void dmub_dcn35_get_current_time(void) { r5_dc_other_asic("dmub_dcn35_get_current_time"); }
void dmub_dcn35_get_diagnostic_data(void);
void dmub_dcn35_get_diagnostic_data(void) { r5_dc_other_asic("dmub_dcn35_get_diagnostic_data"); }
void dmub_dcn35_get_fw_boot_option(void);
void dmub_dcn35_get_fw_boot_option(void) { r5_dc_other_asic("dmub_dcn35_get_fw_boot_option"); }
void dmub_dcn35_get_fw_boot_status(void);
void dmub_dcn35_get_fw_boot_status(void) { r5_dc_other_asic("dmub_dcn35_get_fw_boot_status"); }
void dmub_dcn35_get_gpint_dataout(void);
void dmub_dcn35_get_gpint_dataout(void) { r5_dc_other_asic("dmub_dcn35_get_gpint_dataout"); }
void dmub_dcn35_get_gpint_response(void);
void dmub_dcn35_get_gpint_response(void) { r5_dc_other_asic("dmub_dcn35_get_gpint_response"); }
void dmub_dcn35_get_inbox1_rptr(void);
void dmub_dcn35_get_inbox1_rptr(void) { r5_dc_other_asic("dmub_dcn35_get_inbox1_rptr"); }
void dmub_dcn35_get_inbox1_wptr(void);
void dmub_dcn35_get_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn35_get_inbox1_wptr"); }
void dmub_dcn35_get_outbox0_wptr(void);
void dmub_dcn35_get_outbox0_wptr(void) { r5_dc_other_asic("dmub_dcn35_get_outbox0_wptr"); }
void dmub_dcn35_get_outbox1_wptr(void);
void dmub_dcn35_get_outbox1_wptr(void) { r5_dc_other_asic("dmub_dcn35_get_outbox1_wptr"); }
void dmub_dcn35_get_preos_fw_info(void);
void dmub_dcn35_get_preos_fw_info(void) { r5_dc_other_asic("dmub_dcn35_get_preos_fw_info"); }
void dmub_dcn35_is_gpint_acked(void);
void dmub_dcn35_is_gpint_acked(void) { r5_dc_other_asic("dmub_dcn35_is_gpint_acked"); }
void dmub_dcn35_is_hw_init(void);
void dmub_dcn35_is_hw_init(void) { r5_dc_other_asic("dmub_dcn35_is_hw_init"); }
void dmub_dcn35_is_hw_powered_up(void);
void dmub_dcn35_is_hw_powered_up(void) { r5_dc_other_asic("dmub_dcn35_is_hw_powered_up"); }
void dmub_dcn35_is_supported(void);
void dmub_dcn35_is_supported(void) { r5_dc_other_asic("dmub_dcn35_is_supported"); }
void dmub_dcn35_read_inbox0_ack_register(void);
void dmub_dcn35_read_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn35_read_inbox0_ack_register"); }
void dmub_dcn35_reset(void);
void dmub_dcn35_reset(void) { r5_dc_other_asic("dmub_dcn35_reset"); }
void dmub_dcn35_reset_release(void);
void dmub_dcn35_reset_release(void) { r5_dc_other_asic("dmub_dcn35_reset_release"); }
void dmub_dcn35_send_inbox0_cmd(void);
void dmub_dcn35_send_inbox0_cmd(void) { r5_dc_other_asic("dmub_dcn35_send_inbox0_cmd"); }
void dmub_dcn35_set_gpint(void);
void dmub_dcn35_set_gpint(void) { r5_dc_other_asic("dmub_dcn35_set_gpint"); }
void dmub_dcn35_set_inbox1_wptr(void);
void dmub_dcn35_set_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn35_set_inbox1_wptr"); }
void dmub_dcn35_set_outbox0_rptr(void);
void dmub_dcn35_set_outbox0_rptr(void) { r5_dc_other_asic("dmub_dcn35_set_outbox0_rptr"); }
void dmub_dcn35_set_outbox1_rptr(void);
void dmub_dcn35_set_outbox1_rptr(void) { r5_dc_other_asic("dmub_dcn35_set_outbox1_rptr"); }
void dmub_dcn35_setup_mailbox(void);
void dmub_dcn35_setup_mailbox(void) { r5_dc_other_asic("dmub_dcn35_setup_mailbox"); }
void dmub_dcn35_setup_out_mailbox(void);
void dmub_dcn35_setup_out_mailbox(void) { r5_dc_other_asic("dmub_dcn35_setup_out_mailbox"); }
void dmub_dcn35_setup_outbox0(void);
void dmub_dcn35_setup_outbox0(void) { r5_dc_other_asic("dmub_dcn35_setup_outbox0"); }
void dmub_dcn35_setup_windows(void);
void dmub_dcn35_setup_windows(void) { r5_dc_other_asic("dmub_dcn35_setup_windows"); }
void dmub_dcn35_should_detect(void);
void dmub_dcn35_should_detect(void) { r5_dc_other_asic("dmub_dcn35_should_detect"); }
void dmub_dcn35_skip_dmub_panel_power_sequence(void);
void dmub_dcn35_skip_dmub_panel_power_sequence(void) { r5_dc_other_asic("dmub_dcn35_skip_dmub_panel_power_sequence"); }
void dmub_dcn401_backdoor_load(void);
void dmub_dcn401_backdoor_load(void) { r5_dc_other_asic("dmub_dcn401_backdoor_load"); }
void dmub_dcn401_backdoor_load_zfb_mode(void);
void dmub_dcn401_backdoor_load_zfb_mode(void) { r5_dc_other_asic("dmub_dcn401_backdoor_load_zfb_mode"); }
void dmub_dcn401_clear_inbox0_ack_register(void);
void dmub_dcn401_clear_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn401_clear_inbox0_ack_register"); }
void dmub_dcn401_clear_reg_inbox0_rsp_int_ack(void);
void dmub_dcn401_clear_reg_inbox0_rsp_int_ack(void) { r5_dc_other_asic("dmub_dcn401_clear_reg_inbox0_rsp_int_ack"); }
void dmub_dcn401_configure_dmub_in_system_memory(void);
void dmub_dcn401_configure_dmub_in_system_memory(void) { r5_dc_other_asic("dmub_dcn401_configure_dmub_in_system_memory"); }
void dmub_dcn401_enable_dmub_boot_options(void);
void dmub_dcn401_enable_dmub_boot_options(void) { r5_dc_other_asic("dmub_dcn401_enable_dmub_boot_options"); }
void dmub_dcn401_enable_reg_inbox0_rsp_int(void);
void dmub_dcn401_enable_reg_inbox0_rsp_int(void) { r5_dc_other_asic("dmub_dcn401_enable_reg_inbox0_rsp_int"); }
void dmub_dcn401_enable_reg_outbox0_rdy_int(void);
void dmub_dcn401_enable_reg_outbox0_rdy_int(void) { r5_dc_other_asic("dmub_dcn401_enable_reg_outbox0_rdy_int"); }
void dmub_dcn401_get_current_time(void);
void dmub_dcn401_get_current_time(void) { r5_dc_other_asic("dmub_dcn401_get_current_time"); }
void dmub_dcn401_get_diagnostic_data(void);
void dmub_dcn401_get_diagnostic_data(void) { r5_dc_other_asic("dmub_dcn401_get_diagnostic_data"); }
void dmub_dcn401_get_fw_boot_status(void);
void dmub_dcn401_get_fw_boot_status(void) { r5_dc_other_asic("dmub_dcn401_get_fw_boot_status"); }
void dmub_dcn401_get_gpint_dataout(void);
void dmub_dcn401_get_gpint_dataout(void) { r5_dc_other_asic("dmub_dcn401_get_gpint_dataout"); }
void dmub_dcn401_get_gpint_response(void);
void dmub_dcn401_get_gpint_response(void) { r5_dc_other_asic("dmub_dcn401_get_gpint_response"); }
void dmub_dcn401_get_inbox1_rptr(void);
void dmub_dcn401_get_inbox1_rptr(void) { r5_dc_other_asic("dmub_dcn401_get_inbox1_rptr"); }
void dmub_dcn401_get_inbox1_wptr(void);
void dmub_dcn401_get_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn401_get_inbox1_wptr"); }
void dmub_dcn401_get_outbox0_wptr(void);
void dmub_dcn401_get_outbox0_wptr(void) { r5_dc_other_asic("dmub_dcn401_get_outbox0_wptr"); }
void dmub_dcn401_get_outbox1_wptr(void);
void dmub_dcn401_get_outbox1_wptr(void) { r5_dc_other_asic("dmub_dcn401_get_outbox1_wptr"); }
void dmub_dcn401_is_gpint_acked(void);
void dmub_dcn401_is_gpint_acked(void) { r5_dc_other_asic("dmub_dcn401_is_gpint_acked"); }
void dmub_dcn401_is_hw_init(void);
void dmub_dcn401_is_hw_init(void) { r5_dc_other_asic("dmub_dcn401_is_hw_init"); }
void dmub_dcn401_is_supported(void);
void dmub_dcn401_is_supported(void) { r5_dc_other_asic("dmub_dcn401_is_supported"); }
void dmub_dcn401_read_inbox0_ack_register(void);
void dmub_dcn401_read_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn401_read_inbox0_ack_register"); }
void dmub_dcn401_read_reg_inbox0_cmd_rsp(void);
void dmub_dcn401_read_reg_inbox0_cmd_rsp(void) { r5_dc_other_asic("dmub_dcn401_read_reg_inbox0_cmd_rsp"); }
void dmub_dcn401_read_reg_inbox0_rsp_int_status(void);
void dmub_dcn401_read_reg_inbox0_rsp_int_status(void) { r5_dc_other_asic("dmub_dcn401_read_reg_inbox0_rsp_int_status"); }
void dmub_dcn401_read_reg_outbox0_msg(void);
void dmub_dcn401_read_reg_outbox0_msg(void) { r5_dc_other_asic("dmub_dcn401_read_reg_outbox0_msg"); }
void dmub_dcn401_read_reg_outbox0_rdy_int_status(void);
void dmub_dcn401_read_reg_outbox0_rdy_int_status(void) { r5_dc_other_asic("dmub_dcn401_read_reg_outbox0_rdy_int_status"); }
void dmub_dcn401_read_reg_outbox0_rsp_int_status(void);
void dmub_dcn401_read_reg_outbox0_rsp_int_status(void) { r5_dc_other_asic("dmub_dcn401_read_reg_outbox0_rsp_int_status"); }
void dmub_dcn401_reset(void);
void dmub_dcn401_reset(void) { r5_dc_other_asic("dmub_dcn401_reset"); }
void dmub_dcn401_reset_release(void);
void dmub_dcn401_reset_release(void) { r5_dc_other_asic("dmub_dcn401_reset_release"); }
void dmub_dcn401_send_inbox0_cmd(void);
void dmub_dcn401_send_inbox0_cmd(void) { r5_dc_other_asic("dmub_dcn401_send_inbox0_cmd"); }
void dmub_dcn401_send_reg_inbox0_cmd_msg(void);
void dmub_dcn401_send_reg_inbox0_cmd_msg(void) { r5_dc_other_asic("dmub_dcn401_send_reg_inbox0_cmd_msg"); }
void dmub_dcn401_set_gpint(void);
void dmub_dcn401_set_gpint(void) { r5_dc_other_asic("dmub_dcn401_set_gpint"); }
void dmub_dcn401_set_inbox1_wptr(void);
void dmub_dcn401_set_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn401_set_inbox1_wptr"); }
void dmub_dcn401_set_outbox0_rptr(void);
void dmub_dcn401_set_outbox0_rptr(void) { r5_dc_other_asic("dmub_dcn401_set_outbox0_rptr"); }
void dmub_dcn401_set_outbox1_rptr(void);
void dmub_dcn401_set_outbox1_rptr(void) { r5_dc_other_asic("dmub_dcn401_set_outbox1_rptr"); }
void dmub_dcn401_setup_mailbox(void);
void dmub_dcn401_setup_mailbox(void) { r5_dc_other_asic("dmub_dcn401_setup_mailbox"); }
void dmub_dcn401_setup_out_mailbox(void);
void dmub_dcn401_setup_out_mailbox(void) { r5_dc_other_asic("dmub_dcn401_setup_out_mailbox"); }
void dmub_dcn401_setup_outbox0(void);
void dmub_dcn401_setup_outbox0(void) { r5_dc_other_asic("dmub_dcn401_setup_outbox0"); }
void dmub_dcn401_setup_windows(void);
void dmub_dcn401_setup_windows(void) { r5_dc_other_asic("dmub_dcn401_setup_windows"); }
void dmub_dcn401_skip_dmub_panel_power_sequence(void);
void dmub_dcn401_skip_dmub_panel_power_sequence(void) { r5_dc_other_asic("dmub_dcn401_skip_dmub_panel_power_sequence"); }
void dmub_dcn401_write_reg_inbox0_rsp_int_ack(void);
void dmub_dcn401_write_reg_inbox0_rsp_int_ack(void) { r5_dc_other_asic("dmub_dcn401_write_reg_inbox0_rsp_int_ack"); }
void dmub_dcn401_write_reg_outbox0_rdy_int_ack(void);
void dmub_dcn401_write_reg_outbox0_rdy_int_ack(void) { r5_dc_other_asic("dmub_dcn401_write_reg_outbox0_rdy_int_ack"); }
void dmub_dcn401_write_reg_outbox0_rsp(void);
void dmub_dcn401_write_reg_outbox0_rsp(void) { r5_dc_other_asic("dmub_dcn401_write_reg_outbox0_rsp"); }
void dmub_dcn42_backdoor_load(void);
void dmub_dcn42_backdoor_load(void) { r5_dc_other_asic("dmub_dcn42_backdoor_load"); }
void dmub_dcn42_backdoor_load_zfb_mode(void);
void dmub_dcn42_backdoor_load_zfb_mode(void) { r5_dc_other_asic("dmub_dcn42_backdoor_load_zfb_mode"); }
void dmub_dcn42_clear_inbox0_ack_register(void);
void dmub_dcn42_clear_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn42_clear_inbox0_ack_register"); }
void dmub_dcn42_clear_reg_inbox0_rsp_int_ack(void);
void dmub_dcn42_clear_reg_inbox0_rsp_int_ack(void) { r5_dc_other_asic("dmub_dcn42_clear_reg_inbox0_rsp_int_ack"); }
void dmub_dcn42_configure_dmub_in_system_memory(void);
void dmub_dcn42_configure_dmub_in_system_memory(void) { r5_dc_other_asic("dmub_dcn42_configure_dmub_in_system_memory"); }
void dmub_dcn42_enable_dmub_boot_options(void);
void dmub_dcn42_enable_dmub_boot_options(void) { r5_dc_other_asic("dmub_dcn42_enable_dmub_boot_options"); }
void dmub_dcn42_enable_reg_inbox0_rsp_int(void);
void dmub_dcn42_enable_reg_inbox0_rsp_int(void) { r5_dc_other_asic("dmub_dcn42_enable_reg_inbox0_rsp_int"); }
void dmub_dcn42_enable_reg_outbox0_rdy_int(void);
void dmub_dcn42_enable_reg_outbox0_rdy_int(void) { r5_dc_other_asic("dmub_dcn42_enable_reg_outbox0_rdy_int"); }
void dmub_dcn42_get_current_time(void);
void dmub_dcn42_get_current_time(void) { r5_dc_other_asic("dmub_dcn42_get_current_time"); }
void dmub_dcn42_get_diagnostic_data(void);
void dmub_dcn42_get_diagnostic_data(void) { r5_dc_other_asic("dmub_dcn42_get_diagnostic_data"); }
void dmub_dcn42_get_fw_boot_option(void);
void dmub_dcn42_get_fw_boot_option(void) { r5_dc_other_asic("dmub_dcn42_get_fw_boot_option"); }
void dmub_dcn42_get_fw_boot_status(void);
void dmub_dcn42_get_fw_boot_status(void) { r5_dc_other_asic("dmub_dcn42_get_fw_boot_status"); }
void dmub_dcn42_get_gpint_dataout(void);
void dmub_dcn42_get_gpint_dataout(void) { r5_dc_other_asic("dmub_dcn42_get_gpint_dataout"); }
void dmub_dcn42_get_gpint_response(void);
void dmub_dcn42_get_gpint_response(void) { r5_dc_other_asic("dmub_dcn42_get_gpint_response"); }
void dmub_dcn42_get_inbox1_rptr(void);
void dmub_dcn42_get_inbox1_rptr(void) { r5_dc_other_asic("dmub_dcn42_get_inbox1_rptr"); }
void dmub_dcn42_get_inbox1_wptr(void);
void dmub_dcn42_get_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn42_get_inbox1_wptr"); }
void dmub_dcn42_get_outbox0_wptr(void);
void dmub_dcn42_get_outbox0_wptr(void) { r5_dc_other_asic("dmub_dcn42_get_outbox0_wptr"); }
void dmub_dcn42_get_outbox1_wptr(void);
void dmub_dcn42_get_outbox1_wptr(void) { r5_dc_other_asic("dmub_dcn42_get_outbox1_wptr"); }
void dmub_dcn42_get_preos_fw_info(void);
void dmub_dcn42_get_preos_fw_info(void) { r5_dc_other_asic("dmub_dcn42_get_preos_fw_info"); }
void dmub_dcn42_is_gpint_acked(void);
void dmub_dcn42_is_gpint_acked(void) { r5_dc_other_asic("dmub_dcn42_is_gpint_acked"); }
void dmub_dcn42_is_hw_init(void);
void dmub_dcn42_is_hw_init(void) { r5_dc_other_asic("dmub_dcn42_is_hw_init"); }
void dmub_dcn42_is_hw_powered_up(void);
void dmub_dcn42_is_hw_powered_up(void) { r5_dc_other_asic("dmub_dcn42_is_hw_powered_up"); }
void dmub_dcn42_is_supported(void);
void dmub_dcn42_is_supported(void) { r5_dc_other_asic("dmub_dcn42_is_supported"); }
void dmub_dcn42_read_inbox0_ack_register(void);
void dmub_dcn42_read_inbox0_ack_register(void) { r5_dc_other_asic("dmub_dcn42_read_inbox0_ack_register"); }
void dmub_dcn42_read_reg_inbox0_cmd_rsp(void);
void dmub_dcn42_read_reg_inbox0_cmd_rsp(void) { r5_dc_other_asic("dmub_dcn42_read_reg_inbox0_cmd_rsp"); }
void dmub_dcn42_read_reg_inbox0_rsp_int_status(void);
void dmub_dcn42_read_reg_inbox0_rsp_int_status(void) { r5_dc_other_asic("dmub_dcn42_read_reg_inbox0_rsp_int_status"); }
void dmub_dcn42_read_reg_outbox0_msg(void);
void dmub_dcn42_read_reg_outbox0_msg(void) { r5_dc_other_asic("dmub_dcn42_read_reg_outbox0_msg"); }
void dmub_dcn42_read_reg_outbox0_rdy_int_status(void);
void dmub_dcn42_read_reg_outbox0_rdy_int_status(void) { r5_dc_other_asic("dmub_dcn42_read_reg_outbox0_rdy_int_status"); }
void dmub_dcn42_read_reg_outbox0_rsp_int_status(void);
void dmub_dcn42_read_reg_outbox0_rsp_int_status(void) { r5_dc_other_asic("dmub_dcn42_read_reg_outbox0_rsp_int_status"); }
void dmub_dcn42_reset(void);
void dmub_dcn42_reset(void) { r5_dc_other_asic("dmub_dcn42_reset"); }
void dmub_dcn42_reset_release(void);
void dmub_dcn42_reset_release(void) { r5_dc_other_asic("dmub_dcn42_reset_release"); }
void dmub_dcn42_send_inbox0_cmd(void);
void dmub_dcn42_send_inbox0_cmd(void) { r5_dc_other_asic("dmub_dcn42_send_inbox0_cmd"); }
void dmub_dcn42_send_reg_inbox0_cmd_msg(void);
void dmub_dcn42_send_reg_inbox0_cmd_msg(void) { r5_dc_other_asic("dmub_dcn42_send_reg_inbox0_cmd_msg"); }
void dmub_dcn42_set_gpint(void);
void dmub_dcn42_set_gpint(void) { r5_dc_other_asic("dmub_dcn42_set_gpint"); }
void dmub_dcn42_set_inbox1_wptr(void);
void dmub_dcn42_set_inbox1_wptr(void) { r5_dc_other_asic("dmub_dcn42_set_inbox1_wptr"); }
void dmub_dcn42_set_outbox0_rptr(void);
void dmub_dcn42_set_outbox0_rptr(void) { r5_dc_other_asic("dmub_dcn42_set_outbox0_rptr"); }
void dmub_dcn42_set_outbox1_rptr(void);
void dmub_dcn42_set_outbox1_rptr(void) { r5_dc_other_asic("dmub_dcn42_set_outbox1_rptr"); }
void dmub_dcn42_setup_mailbox(void);
void dmub_dcn42_setup_mailbox(void) { r5_dc_other_asic("dmub_dcn42_setup_mailbox"); }
void dmub_dcn42_setup_out_mailbox(void);
void dmub_dcn42_setup_out_mailbox(void) { r5_dc_other_asic("dmub_dcn42_setup_out_mailbox"); }
void dmub_dcn42_setup_outbox0(void);
void dmub_dcn42_setup_outbox0(void) { r5_dc_other_asic("dmub_dcn42_setup_outbox0"); }
void dmub_dcn42_setup_windows(void);
void dmub_dcn42_setup_windows(void) { r5_dc_other_asic("dmub_dcn42_setup_windows"); }
void dmub_dcn42_should_detect(void);
void dmub_dcn42_should_detect(void) { r5_dc_other_asic("dmub_dcn42_should_detect"); }
void dmub_dcn42_skip_dmub_panel_power_sequence(void);
void dmub_dcn42_skip_dmub_panel_power_sequence(void) { r5_dc_other_asic("dmub_dcn42_skip_dmub_panel_power_sequence"); }
void dmub_dcn42_write_reg_inbox0_rsp_int_ack(void);
void dmub_dcn42_write_reg_inbox0_rsp_int_ack(void) { r5_dc_other_asic("dmub_dcn42_write_reg_inbox0_rsp_int_ack"); }
void dmub_dcn42_write_reg_outbox0_rdy_int_ack(void);
void dmub_dcn42_write_reg_outbox0_rdy_int_ack(void) { r5_dc_other_asic("dmub_dcn42_write_reg_outbox0_rdy_int_ack"); }
void dmub_dcn42_write_reg_outbox0_rsp(void);
void dmub_dcn42_write_reg_outbox0_rsp(void) { r5_dc_other_asic("dmub_dcn42_write_reg_outbox0_rsp"); }
void dmub_srv_dcn32_regs_init(void);
void dmub_srv_dcn32_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn32_regs_init"); }
void dmub_srv_dcn351_regs_init(void);
void dmub_srv_dcn351_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn351_regs_init"); }
void dmub_srv_dcn35_regs_init(void);
void dmub_srv_dcn35_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn35_regs_init"); }
void dmub_srv_dcn36_regs_init(void);
void dmub_srv_dcn36_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn36_regs_init"); }
void dmub_srv_dcn42_regs_init(void);
void dmub_srv_dcn42_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn42_regs_init"); }
void dmub_srv_dcn42b_regs_init(void);
void dmub_srv_dcn42b_regs_init(void) { r5_dc_other_asic("dmub_srv_dcn42b_regs_init"); }
void drm_dsc_compute_rc_parameters(void);
void drm_dsc_compute_rc_parameters(void) { r5_dc_other_asic("drm_dsc_compute_rc_parameters"); }
void drm_dsc_pps_payload_pack(void);
void drm_dsc_pps_payload_pack(void) { r5_dc_other_asic("drm_dsc_pps_payload_pack"); }
void dscl32_spl_calc_lb_num_partitions(void);
void dscl32_spl_calc_lb_num_partitions(void) { r5_dc_other_asic("dscl32_spl_calc_lb_num_partitions"); }
void dscl401_spl_calc_lb_num_partitions(void);
void dscl401_spl_calc_lb_num_partitions(void) { r5_dc_other_asic("dscl401_spl_calc_lb_num_partitions"); }
void spl_calculate_scaler_params(void);
void spl_calculate_scaler_params(void) { r5_dc_other_asic("spl_calculate_scaler_params"); }
void vg_clk_mgr_construct(void);
void vg_clk_mgr_construct(void) { r5_dc_other_asic("vg_clk_mgr_construct"); }
void vg_clk_mgr_destroy(void);
void vg_clk_mgr_destroy(void) { r5_dc_other_asic("vg_clk_mgr_destroy"); }
