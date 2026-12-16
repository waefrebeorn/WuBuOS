# ── Object Lists ────────────────────────────────────────────────

# JIT source files (always linked together — self-hosted encoder/disasm/regalloc/minic)
# -ldl is needed for dlopen/dlsym in the MIR backend
JIT_SRCS = $(JIT)/jit.c $(JIT)/jit_encode.c $(JIT)/wubu_x86.c $(JIT)/wubu_arm64.c $(JIT)/wubu_rv64.c $(JIT)/wubu_wasm.c $(JIT)/wubu_disasm.c $(JIT)/x86_regalloc.c $(JIT)/jit_codegen_x86.c $(JIT)/jit_codegen_arm64.c $(JIT)/jit_codegen_rv64.c $(JIT)/jit_codegen_wasm.c $(JIT)/jit_minic_cg.c $(JIT)/jit_minic.c $(JIT)/jit_minic_expr.c $(JIT)/jit_minic_token.c $(JIT)/jit_minic_type.c $(JIT)/jit_minic_loop.c $(JIT)/jit_branch_profile.c -ldl

WUBU_DOS_EMU_OBJS = $(RT)/wubu_dos_emu.o $(RT)/wubu_dos_emu_mem.o $(RT)/wubu_dos_emu_regs.o $(RT)/wubu_dos_emu_alu.o $(RT)/wubu_dos_emu_int.o $(RT)/wubu_dos_emu_decode.o

# ── Kernel Objects ───────────────────────────────────────────────
# (one per line for readability + diffability)
# interrupt.c is split into 3 focused modules:
#   interrupt.o              — core IDT setup + dispatch
#   interrupt_exceptions.o   — exception handlers (double fault, NMI, page fault, GPF)
#   interrupt_syscall.o      — syscall registration + management table
KERNEL_OBJS = $(KERNEL)/WuBuKernel/src/wubu_driver_contract.o \
              $(KERNEL)/WuBuKernel/src/wubu_cap.o \
              $(KERNEL)/memory.o $(KERNEL)/tasking.o $(KERNEL)/vbe.o $(KERNEL)/vbe_font.o \
              $(KERNEL)/input.o $(KERNEL)/interrupt.o $(KERNEL)/interrupt_pic.o \
              $(KERNEL)/interrupt_apic.o $(KERNEL)/interrupt_pit.o \
              $(KERNEL)/interrupt_syscall.o $(KERNEL)/interrupt_timer.o \
              $(KERNEL)/interrupt_exceptions.o \
              $(KERNEL)/isr_stubs.o $(KERNEL)/fat32.o $(KERNEL)/fat32_fat.o \
              $(KERNEL)/fat32_dir.o $(KERNEL)/fat32_file.o \
              $(KERNEL)/fat32_format.o $(KERNEL)/fat32_name.o \
              $(KERNEL)/fat32_cluster.o $(KERNEL)/wubu_lfn.o \
              $(KERNEL)/ahci.o $(KERNEL)/wubu_virtqueue.o \
              $(KERNEL)/wubu_virtio_pci_modern.o \
              $(KERNEL)/wubu_virtio_blk.o \
              $(KERNEL)/wubu_virtio_net.o $(KERNEL)/wubu_netstack.o \
              $(KERNEL)/txfs.o $(KERNEL)/wubu_crc32.o $(KERNEL)/wubu_str.o $(KERNEL)/wubu_gaad.o \
              $(KERNEL)/wubu_agi_kernel.o $(KERNEL)/wubu_attest.o \
              $(KERNEL)/wubu_self_test.o \
              $(KERNEL)/wubu_hive.o \
              $(KERNEL)/wubu_bonzi.o $(KERNEL)/wubu_apic.o \
              $(KERNEL)/wubu_pci.o $(KERNEL)/wubu_console.o \
              $(KERNEL)/wubu_console_cmds.o $(KERNEL)/wubu_console_drv.o \
              $(KERNEL)/wubu_fbterm.o $(KERNEL)/wubu_metal_model.o \
              $(KERNEL)/wubu_drv.o $(KERNEL)/wubu_drv_nvme.o \
              $(KERNEL)/wubu_drv_net.o $(KERNEL)/wubu_drv_hda.o \
              $(KERNEL)/wubu_drv_gpu.o $(KERNEL)/wubu_drv_battery.o \
              $(KERNEL)/wubu_drv_ahci.o \
              $(KERNEL)/wubu_drv_sd.o $(KERNEL)/wubu_drv_usb.o \
              $(KERNEL)/wubu_drv_thermal.o $(KERNEL)/wubu_world.o \
              $(KERNEL)/wubu_kvfs.o \
              $(KERNEL)/wubu_drv_virtio.o $(KERNEL)/wubu_drv_arm.o \
              $(KERNEL)/wubu_drv_intel.o \
              $(KERNEL)/wubu_console_colonel.o $(KERNEL)/wubu_console_recovery.o \
              $(KERNEL)/wubu_ktheme.o $(KERNEL)/wubu_hid.o \
              $(KERNEL)/wubu_verifier.o $(KERNEL)/wubu_tss.o \
              $(KERNEL)/wubu_sync.o $(KERNEL)/wubu_vmm.o \
              $(KERNEL)/wubu_memmap.o $(KERNEL)/wubu_serial.o \
              $(KERNEL)/wubu_sha256.o $(KERNEL)/wubu_rtc.o \
              $(KERNEL)/wubu_acpi.o $(KERNEL)/wubu_wdt.o $(KERNEL)/wubu_wdt_logic.o \
              $(KERNEL)/wubu_hpet.o $(KERNEL)/wubu_crash.o \
              $(KERNEL)/wubu_smbios.o $(KERNEL)/wubu_vdso.o $(KERNEL)/wubu_swap.o \
              $(KERNEL)/wubu_as.o \
              $(KERNEL)/wubu_user.o $(KERNEL)/wubu_iommu.o \
              $(KERNEL)/wubu_smp.o $(KERNEL)/wubu_smp_tramp.o \
              $(KERNEL)/wubu_xhci.o \
              $(KERNEL)/wubu_recovery.o $(KERNEL)/wubu_atom.o \
              $(KERNEL)/wubu_psych.o $(KERNEL)/wubu_bonzi_study.o $(KERNEL)/wubu_tutor.o \
              $(KERNEL)/tasking_switch.o $(KERNEL)/ps2.o \
              $(KERNEL)/wubu_math.o $(KERNEL)/libc.o $(KERNEL)/libc_string.o $(KERNEL)/klog.o $(KERNEL)/wubu_pe.o $(KERNEL)/wubu_pe_personality.o $(KERNEL)/wubu_modsym.o $(KERNEL)/wubu_zx.o $(KERNEL)/wubu_zxreg.o $(KERNEL)/wubu_9pc.o $(KERNEL)/wubu_9psrv.o $(KERNEL)/wubu_n9.o $(KERNEL)/wubu_elf.o $(KERNEL)/wubu_macho.o \
              $(KERNEL)/wubu_lzx.o $(KERNEL)/wubu_inflate.o $(KERNEL)/wubu_zip.o $(KERNEL)/wubu_cab.o \
              $(KERNEL)/wubu_hw_detect.o \
              $(KERNEL)/wubu_gpu_icd.o \
              $(KERNEL)/wubu_probe.o \
              $(KERNEL)/wubu_probe_matrix.o $(KERNEL)/wubu_audio.o \
              $(KERNEL)/wubu_storage.o $(KERNEL)/wubu_net.o \
              $(KERNEL)/wubu_input.o $(KERNEL)/wubu_display.o \
              $(KERNEL)/wubu_usbf.o \
              $(KERNEL)/wubu_power.o \
              $(KERNEL)/wubu_peripheral.o \
              $(KERNEL)/wubu_virt.o \
              $(KERNEL)/wubu_sensor.o \
              $(KERNEL)/wubu_can.o \
              $(KERNEL)/wubu_mem.o \
              $(KERNEL)/wubu_accel.o \
              $(KERNEL)/wubu_camera.o \
              $(KERNEL)/wubu_bt.o \
              $(KERNEL)/wubu_codec.o \
              $(KERNEL)/wubu_raid.o \
              $(KERNEL)/wubu_fingerprint.o \
              $(KERNEL)/wubu_fpga.o \
              $(KERNEL)/wubu_wifi7.o \
              $(KERNEL)/wubu_pmicaudio.o \
              $(KERNEL)/wubu_switchdev.o \
              $(KERNEL)/wubu_securekey.o \
              $(KERNEL)/wubu_panel.o \
              $(KERNEL)/wubu_phy.o \
              $(KERNEL)/wubu_bus.o \
              $(KERNEL)/wubu_clock.o \
              $(KERNEL)/wubu_video.o \
              $(KERNEL)/wubu_nicoffload.o \
              $(KERNEL)/wubu_pm.o \
              $(KERNEL)/wubu_usb4.o \
              $(KERNEL)/wubu_compute.o \
              $(KERNEL)/wubu_vlanaudio.o \
              $(KERNEL)/wubu_sata.o \
              $(KERNEL)/wubu_drmx.o \
              $(KERNEL)/wubu_ptp.o \
              $(KERNEL)/wubu_tpm.o \
              $(KERNEL)/wubu_touch.o \
              $(KERNEL)/wubu_psr.o \
              $(KERNEL)/wubu_dspmode.o \
              $(KERNEL)/wubu_multigig.o \
              $(KERNEL)/wubu_gamepad.o \
              $(KERNEL)/wubu_rdma.o \
              $(KERNEL)/wubu_zoned.o \
              $(KERNEL)/wubu_vrr.o \
              $(KERNEL)/wubu_qos.o \
              $(KERNEL)/wubu_hidadv.o \
              $(KERNEL)/wubu_backlight.o \
              $(KERNEL)/wubu_mixgraph.o \
              $(KERNEL)/wubu_raidcache.o \
              $(KERNEL)/wubu_pd.o \
              $(KERNEL)/wubu_calib.o \
              $(KERNEL)/wubu_eq.o \
              $(KERNEL)/wubu_gadget.o \
              $(KERNEL)/wubu_ucode.o \
              $(KERNEL)/wubu_ptp_sync.o \
              $(KERNEL)/wubu_hdr.o \
              $(KERNEL)/wubu_wifi_reg.o \
              $(KERNEL)/wubu_trim.o \
              $(KERNEL)/wubu_mst.o \
              $(KERNEL)/wubu_thermal.o \
              $(KERNEL)/wubu_ns.o \
              $(KERNEL)/wubu_fc.o \
              $(KERNEL)/wubu_gpusensor.o \
              $(KERNEL)/wubu_fw.o \
              $(KERNEL)/wubu_ima.o \
              $(KERNEL)/wubu_colormgmt.o \
              $(KERNEL)/wubu_loudness.o \
              $(KERNEL)/wubu_gpusched.o \
              $(KERNEL)/wubu_porttiming.o \
              $(KERNEL)/wubu_codecgraph.o \
              $(KERNEL)/wubu_flush.o \
              $(KERNEL)/wubu_perf.o \
              $(KERNEL)/wubu_pcmring.o \
              $(KERNEL)/wubu_bcache.o \
              $(KERNEL)/wubu_fantml.o \
              $(KERNEL)/wubu_pcmlink.o \
              $(KERNEL)/wubu_lvm.o \
              $(KERNEL)/wubu_vram.o \
              $(KERNEL)/wubu_spdif.o \
              $(KERNEL)/wubu_cmb.o \
              $(KERNEL)/wubu_backlightpwm.o \
              $(KERNEL)/wubu_aec.o \
              $(KERNEL)/wubu_dedup.o \
              $(KERNEL)/wubu_gpuband.o \
              $(KERNEL)/wubu_compress.o \
              $(KERNEL)/wubu_filter.o \
              $(KERNEL)/wubu_ducking.o \
              $(KERNEL)/wubu_pdpolicy.o \
              $(KERNEL)/wubu_gpurst.o \
              $(KERNEL)/wubu_iosched.o \
              $(KERNEL)/wubu_wifiutil.o \
              $(KERNEL)/wubu_ddcci.o \
              $(KERNEL)/wubu_samplerate.o \
              $(KERNEL)/wubu_smart.o \
              $(KERNEL)/wubu_overclock.o \
              $(KERNEL)/wubu_dspgraph.o \
              $(KERNEL)/wubu_smr.o \
              $(KERNEL)/wubu_computectx.o \
              $(KERNEL)/wubu_chanmap.o \
              $(KERNEL)/wubu_dmcrypt.o \
              $(KERNEL)/wubu_voltagectl.o \
              $(KERNEL)/wubu_dapm.o \
              $(KERNEL)/wubu_mdraid.o \
              $(KERNEL)/wubu_gpucsched.o \
              $(KERNEL)/wubu_dsptrace.o \
              $(KERNEL)/wubu_nvmepower.o \
              $(KERNEL)/wubu_gpufwupd.o \
              $(KERNEL)/wubu_bthfp.o \
              $(KERNEL)/wubu_zoneappend.o \
              $(KERNEL)/wubu_zonefmt.o \
              $(KERNEL)/wubu_gpushader.o \
              $(KERNEL)/wubu_bta2dp.o \
              $(KERNEL)/wubu_gpufw.o \
              $(KERNEL)/wubu_btaudio.o \
              $(KERNEL)/wubu_gpumem.o \
              $(KERNEL)/wubu_btclassic.o \
              $(KERNEL)/wubu_zonecap.o \
              $(KERNEL)/wubu_vpudecode.o \
              $(KERNEL)/wubu_btamesh.o \
              $(KERNEL)/wubu_zonseqwrite.o \
              $(KERNEL)/wubu_vpuencode.o \
              $(KERNEL)/wubu_leaudio.o \
              $(KERNEL)/wubu_nvmehotplug.o \
              $(KERNEL)/wubu_gpudc.o \
              $(KERNEL)/wubu_btbeacon.o \
              $(KERNEL)/wubu_gamepaddz.o \
              $(KERNEL)/wubu_rendernode.o \
              $(KERNEL)/wubu_auracast.o \
              $(KERNEL)/wubu_nvme_gen5.o \
              $(KERNEL)/wubu_intelgpu.o \
              $(KERNEL)/wubu_bap.o \
              $(KERNEL)/wubu_nvme_gen4.o \
              $(KERNEL)/wubu_radeon_legacy.o \
              $(KERNEL)/wubu_radeon_6000.o \
              $(KERNEL)/wubu_radeon_5000.o \
              $(KERNEL)/wubu_intel_gma.o \
              $(KERNEL)/wubu_adreno700.o \
              $(KERNEL)/wubu_mali_g52.o \
              $(KERNEL)/wubu_mali_g720.o \
              $(KERNEL)/wubu_adreno600.o \
              $(KERNEL)/wubu_mali_g77.o \
              $(KERNEL)/wubu_vc4.o \
              $(KERNEL)/wubu_vc6.o \
              $(KERNEL)/wubu_powervr.o \
              $(KERNEL)/wubu_xe3.o \
              $(KERNEL)/wubu_nvidia_fermi.o \
              $(KERNEL)/wubu_drm_probe.o \
              $(KERNEL)/wubu_nvidia_kepler.o \
              $(KERNEL)/wubu_nvidia_maxwell.o \
              $(KERNEL)/wubu_nvidia_turing.o \
              $(KERNEL)/wubu_intel_icelake.o \
              $(KERNEL)/wubu_vega.o \
              $(KERNEL)/wubu_quadro.o \
              $(KERNEL)/wubu_cuda.o \
              $(KERNEL)/wubu_vulkan14.o \
              $(KERNEL)/wubu_instinct.o \
              $(KERNEL)/wubu_opencl.o \
              $(KERNEL)/wubu_gt2xx.o \
              $(KERNEL)/wubu_ampere.o \
              $(KERNEL)/wubu_renoir.o \
              $(KERNEL)/wubu_arctic_islands.o \
              $(KERNEL)/wubu_volcanic_islands.o \
              $(KERNEL)/wubu_intel_skylake.o \
              $(KERNEL)/wubu_navi10.o \
              $(KERNEL)/wubu_nvidia_volta.o \
              $(KERNEL)/wubu_nvidia_pascal.o \
              $(KERNEL)/wubu_gpukms.o \
              $(KERNEL)/wubu_gamepadbm.o \
              $(KERNEL)/wubu_leaudioldr.o \
              $(KERNEL)/wubu_spdiftx.o \
              $(KERNEL)/wubu_blkqos.o \
              $(KERNEL)/wubu_memmgr.o \
              $(KERNEL)/wubu_jackdetect.o \
              $(KERNEL)/wubu_ioprio.o \
              $(KERNEL)/wubu_perfmon.o \
              $(KERNEL)/wubu_pcmplugin.o \
              $(KERNEL)/wubu_dax.o \
              $(KERNEL)/wubu_fbcon.o \
              $(KERNEL)/wubu_jackstate.o \
              $(KERNEL)/wubu_storagesched.o \
              $(KERNEL)/wubu_fencesync.o \
              $(KERNEL)/wubu_jackimpedance.o \
              $(KERNEL)/wubu_writeback.o \
              $(KERNEL)/wubu_thermalthrottle.o \
              $(KERNEL)/wubu_compressor.o \
              $(KERNEL)/wubu_raid5.o \
              $(KERNEL)/wubu_smc.o \
              $(KERNEL)/wubu_ieccontrol.o \
              $(KERNEL)/wubu_flush2.o \
              $(KERNEL)/wubu_mmu.o \
              $(KERNEL)/wubu_dappath.o \
              $(KERNEL)/wubu_bio.o \
              $(KERNEL)/wubu_encode.o \
              $(KERNEL)/wubu_spdifstatus.o \
              $(KERNEL)/wubu_devmapper.o \
              $(KERNEL)/wubu_decode.o \
              $(KERNEL)/wubu_audiofw.o \
              $(KERNEL)/wubu_nfsmount.o \
              $(KERNEL)/wubu_drm.o \
              $(KERNEL)/wubu_mixergraph.o \
              $(KERNEL)/wubu_nfsclient.o \
              $(KERNEL)/wubu_vblank.o \
              $(KERNEL)/wubu_spdifrx.o \
              $(KERNEL)/wubu_fusefs.o \
              $(KERNEL)/wubu_jack.o \
              $(KERNEL)/wubu_uas.o \
              $(KERNEL)/wubu_powergate.o \
              $(KERNEL)/wubu_dapmwidget.o \
              $(KERNEL)/wubu_znszone.o \
              $(KERNEL)/wubu_uac.o \
              $(KERNEL)/wubu_pcipme.o \
              $(KERNEL)/wubu_fence.o \

# ── Metal Objects ────────────────────────────────────────────────
METAL_OBJS = $(HOSTED)/wubu_metal.o $(HOSTED)/wubu_metal_evdev.o $(HOSTED)/wubu_metal_x11.o $(HOSTED)/wubu_metal_vulkan.o $(HOSTED)/wubu_metal_drm.o

# ── Hosted Objects ───────────────────────────────────────────────
HOSTED_OBJS_LIST = $(HOSTED)/wubu_gbm.o $(HOSTED)/wubu_vulkan_loader.o $(HOSTED)/wubu_vulkan_swapchain.o $(HOSTED)/wubu_vulkan_cmd.o $(HOSTED)/wubu_vulkan_compute.o $(HOSTED)/wubu_vulkan_util.o $(HOSTED)/wubu_vk_effect.o $(HOSTED)/wubu_metal_audio.o
# EDR agent sources linked by gui_shot (the brain build defines its own
# copy of this list; kept in sync here so the wubuos recipe resolves).
EDR_SRC = $(RT)/wubu_edr.c $(RT)/edr/edr_core.c $(RT)/edr/edr_proc_pin.c $(RT)/edr/edr_fanotify.c


# ── JIT Objects ──────────────────────────────────────────────────
JIT_OBJS = $(JIT)/jit.o $(JIT)/jit_encode.o $(JIT)/wubu_x86.o $(JIT)/wubu_arm64.o $(JIT)/wubu_disasm.o $(JIT)/x86_regalloc.o $(JIT)/jit_codegen_x86.o $(JIT)/jit_codegen_arm64.o $(JIT)/jit_minic.o $(JIT)/jit_minic_expr.o $(JIT)/jit_minic_token.o

# ── GUI Objects ──────────────────────────────────────────────────
GUI_OBJS = $(GUI)/compositor/gui_dbuf.o $(GUI)/wubu_widgets.c $(GUI)/wubu_theme.o $(GUI)/wubu_settings.o $(GUI)/wubu_settings_defaults.o $(GUI)/wubu_settings_io.o $(RT)/wubu_json.o $(RT)/wubu_utf8.o $(RT)/wubu_inflate.o $(RT)/wubu_pixmap.o $(RT)/wubu_gif.o $(RT)/wubu_jpeg.o $(RT)/wubu_jpeg_core.o $(RT)/wubu_jpeg_prog.o $(GUI)/wubu_session.o $(GUI)/wubu_session_autostart.o $(GUI)/shell/wubu_notify.o $(GUI)/wubu_clipboard.o $(GUI)/wubu_clipboard_wl.o $(GUI)/wubu_clipboard_mime.o $(GUI)/wubu_screenshot.o $(GUI)/wubu_screenshot_draw.o $(GUI)/wubu_screenshot_png.o $(GUI)/wubu_wayland_fallback.o $(GUI)/wubu_mime.o $(GUI)/wubu_mime_desktop.o $(GUI)/wubu_trash.o $(GUI)/wubu_proton.o $(GUI)/wubu_ui_hosted.o $(GUI)/wubu_proton_util.o $(GUI)/wubu_proton_dxvk.o $(GUI)/wubu_proton_exec.o $(GUI)/wubu_proton_config.o $(GUI)/wubu_gamelib.o $(GUI)/wubu_gamelib_config.o $(GUI)/wubu_gamelib_startmenu.o $(GUI)/wubu_gamelib_playtime.o $(GUI)/wubu_gamelib_scan.o $(GUI)/wubu_deploy.o $(GUI)/wubu_deploy_config.o $(GUI)/wubu_deploy_util.o $(GUI)/wubu_deploy_gen.o $(GUI)/wubu_pkgmgr.o $(GUI)/wubu_pkgmgr_resolve.o $(GUI)/wubu_pkgmgr_verify.o $(GUI)/wubu_pkgmgr_manifest.o $(GUI)/wubu_pkgmgr_db.o $(GUI)/wubu_pkgmgr_pkg.o $(GUI)/wubu_pkgmgr_install.o $(GUI)/wubu_pkgmgr_txn.o $(GUI)/wubu_pkgmgr_remote.o $(GUI)/wubu_pkgmgr_fetch.o $(GUI)/wm.o $(GUI)/wm_frame_policy.c $(GUI)/wm_damage.c $(GUI)/wm_frame_live.c \
	$(GUI)/wm_cursor.c $(GUI)/wm_window.o $(GUI)/wm_icon_registry.o $(GUI)/wm_input.o $(GUI)/wm_layout.c $(GUI)/wm_wallpaper.c $(GUI)/shell/wm_icons.c $(GUI)/shell/wm_icon_glyphs.c $(GUI)/wm_render.c $(GUI)/wm_content.c $(GUI)/shell/wm_rim.o $(GUI)/shell/wm_slime.o $(GUI)/shell/wm_systray.c $(GUI)/shell/wm_ctxmenu.c $(GUI)/shell/wm_clock.c $(GUI)/shell/wm_ctxmenu_engine.c $(GUI)/icons/wubu_action_icons.c $(GUI)/wm_window_state.c $(GUI)/shell/holyc_repl.c $(GUI)/shell/desktop_icons.c $(GUI)/shell/wm_taskbar.c $(GUI)/shell/taskbar_tasks.c $(GUI)/shell/wm_overview.c $(GUI)/shell/wubu_osd.c $(GUI)/shell/quick_settings.c $(GUI)/shell/file_picker.c $(GUI)/shell/print_dialog.c $(GUI)/shell/alt_tab_switcher.c $(GUI)/shell/taskbar_overflow_menu.c $(GUI)/shell/projection_flyout.c $(GUI)/shell/win11_snap.c $(GUI)/shell/win11_widgets.c $(GUI)/shell/win11_shell.c $(GUI)/shell/run_dialog.c $(GUI)/shell/power_menu.c $(GUI)/shell/wubu_screensaver.c $(GUI)/shell/wubu_lock_screen.c $(KERNEL)/wubu_gesture.c $(GUI)/shell/wubu_wallpaper.o $(GUI)/buddy_sprite.o $(GUI)/buddy_orb_draw.o $(RT)/wubu_buddy_orb.o $(GUI)/wubu_mascot.o $(GUI)/wubu_image_ffmpeg.o $(GUI)/shell/shell_session.o $(GUI)/shell/startmenu.o $(GUI)/shell/startmenu_db.o $(GUI)/shell/startmenu_search.o $(GUI)/shell/startmenu_tree.o $(GUI)/shell/startmenu_power.o $(GUI)/explorer.o $(GUI)/explorer_input.o $(GUI)/explorer_ops.o $(GUI)/explorer_rename.c $(GUI)/explorer_props.c $(GUI)/file_assoc.o $(GUI)/explorer_info.o $(GUI)/explorer_format.o $(GUI)/explorer_drives.o $(GUI)/explorer_tree.o $(GUI)/explorer_preview.o $(GUI)/explorer_menubar.c $(GUI)/explorer_columns.c $(GUI)/explorer_ctxmenu_render.c $(GUI)/explorer_render.o $(GUI)/shell/file_type_icons.o $(GUI)/shell/preview_decode.o $(GUI)/explorer_tree_render.o $(GUI)/explorer_search.o $(GUI)/explorer_toolbar.o $(GUI)/explorer_library.o $(GUI)/explorer_fs.c $(GUI)/explorer_fsops.c $(GUI)/term.c $(GUI)/term_tabs.c $(GUI)/term_render.c $(GUI)/term_ansi.c $(GUI)/term_pty.c $(GUI)/daemon_panel.c $(GUI)/guests_panel.o $(RT)/wubu_daemon_client.o $(GUI)/service_mgr.c $(GUI)/dos_guest_view.c $(GUI)/gui_blit.o $(GUI)/shell/window_chrome.c $(GUI)/shell/shell_text.c $(GUI)/shell/shell_text_vbe.c $(RT)/wubu_text_face.c $(RT)/wubu_text_cache.c $(RT)/wubu_truetype.c $(RT)/wubu_truetype_raster.c $(GUI)/era_apps.c $(APPS)/getting_started.c $(APPS)/wubu_walkthrough.c $(APPS)/wubu_tutorial.c $(APPS)/vws_designer.c $(APPS)/wet_applet.c $(GUI)/vws/vws_wua.c $(GUI)/vws/vws_form.c $(GUI)/vws/vws_templates.c $(GUI)/vws/vws_emit.c $(GUI)/vws/vws_load.c $(GUI)/control_panel.c $(GUI)/control_panel_text.c $(GUI)/control_panel_hardware.c $(GUI)/control_panel_firmware.c $(GUI)/control_panel_mirror.c $(GUI)/control_panel_account.c $(GUI)/control_panel_limits.c $(GUI)/control_panel_signin.c $(GUI)/control_panel_display.c $(GUI)/control_panel_network.c $(GUI)/control_panel_ai.c $(GUI)/control_panel_people.c $(GUI)/control_panel_programs.c $(GUI)/control_panel_theme.c $(RT)/wubu_ai_link.c $(RT)/wubu_people.c $(RT)/wubu_pkgx.c $(GUI)/big_picture.c $(GUI)/big_picture_games.c $(GUI)/shell/wm_tray_world.c $(GUI)/shell/wm_toast.c $(GUI)/shell/parental_guard.o $(GUI)/shell/pin_confirm.o $(GUI)/shell/open_with_dialog.o $(GUI)/shell/choice_dialog.o $(GUI)/shell/add_to_library_dialog.o $(GUI)/shell/crash_notice.c $(GUI)/shell/wubu_shell_greeter.o $(GUI)/shell/wm_shadow.o $(GUI)/gfx/gfx_surface.o $(GUI)/gfx/wubu_scroll.o $(GUI)/gfx/gfx_blend.o $(GUI)/gfx/gfx_shape.o $(GUI)/gfx/gfx_blur.o $(GUI)/wubu_pkgmgr_sync_panel.o $(GUI)/wubu_pkgmgr_revoke_sync.o $(GUI)/wubu_pkgmgr_revoke_feed.o $(GUI)/wubu_pkg_sign.o $(GUI)/wubu_pkg_ed25519.o

# ── Bridge Objects ───────────────────────────────────────────────
BRIDGE_OBJS = $(BRIDGE)/bridge.o $(BRIDGE)/vbe_ws_bridge.o $(BRIDGE)/wubu_syscall.o $(BRIDGE)/wubu_syscall_vbe.o

# ── App Objects ──────────────────────────────────────────────────
APP_OBJS = $(APPS)/repl.o $(APPS)/notepad.o $(APPS)/wubu_editor.o $(APPS)/wubu_editor_bookmark.o $(APPS)/wubu_editor_macro.o $(APPS)/wubu_editor_undo.o $(APPS)/wubu_editor_selection.o $(APPS)/wubu_editor_find.o $(APPS)/wubu_canvas_layers.o $(APPS)/wubu_canvas_draw.o $(APPS)/wubu_canvas_filter.o $(APPS)/wubu_canvas_transform.o $(APPS)/wubu_canvas_plugin.o $(APPS)/wubu_canvas_undo.o $(APPS)/wubu_canvas_blend.o $(APPS)/wubu_canvas_io.o $(APPS)/wubu_image_codec.o $(APPS)/wubu_canvas_io_ppm.o $(APPS)/wubu_codec.o $(APPS)/apps.o $(APPS)/wubu_petdex.o $(APPS)/apps_wet.o $(APPS)/cmd/cmd.o $(APPS)/app_canvas.o $(APPS)/app_explorer.o $(APPS)/notes.o $(APPS)/todo.o $(APPS)/music.o \
           $(APPS)/calc/calc.o $(APPS)/calc/calc_math.o $(APPS)/taskmgr/taskmgr.o $(APPS)/regedit/regedit.o \
           $(APPS)/control/control.o $(APPS)/editor/editor.o \
           $(APPS)/bonzi/bonzi.o $(APPS)/comfy/comfy.o $(APPS)/tandem/tandem.o \
          

# ── WorldSim Objects ─────────────────────────────────────────────
WS_OBJS = $(WS)/terrain.o $(WS)/entity.o $(WS)/physics.o $(WS)/render.o $(WS)/sim.o

# ── Compiler Objects ─────────────────────────────────────────────
COMP_OBJS = $(COMP)/holyd_lexer.o $(COMP)/holyd_parse.o $(COMP)/holyd_parse_ast.o $(COMP)/holyd_codegen.o $(COMP)/holyd_codegen_emit.o $(COMP)/holyd_codegen_expr.o $(COMP)/holyd_codegen_stmt.o $(COMP)/holyd_codegen_api.o $(COMP)/wubu_preproc.o $(COMP)/holyd_runtime.o $(COMP)/holyd_ptx.o $(COMP)/wubu_mir.o $(COMP)/wubu_mir_opt.o $(COMP)/wubu_mir_lower.o $(COMP)/x86_peephole.o $(COMP)/wubu_isa_driver.o $(COMP)/wubu_isa_x86_64.o $(COMP)/wubu_isa_arm64.o $(COMP)/wubu_isa_m68k.o $(COMP)/wubu_m68k_interp.o $(COMP)/wubu_isa_8086.o $(COMP)/wubu_isa_riscv.o $(RT)/wubu_riscv_interp.o $(COMP)/wubu_isa_6502.o $(RT)/wubu_6502_interp.o $(COMP)/wubu_isa_z80.o $(COMP)/wubu_z80_interp.o $(COMP)/wubu_softfloat.o $(COMP)/holyd_mir_eval.o $(COMP)/wubu_elf64_cubin.o $(COMP)/wubu_host_tensor.o $(COMP)/wubu_isa_amdgpu.o $(COMP)/wubu_isa_pic.o $(COMP)/wubu_isa_spirv.o $(COMP)/wubu_isa_vulkan.o $(COMP)/wubu_mir_fuse.o $(COMP)/wubu_mir_gvn.o $(COMP)/wubu_mir_interp.o $(COMP)/wubu_mir_regalloc.o $(COMP)/wubu_mir_sccp.o $(COMP)/wubu_mir_ssa.o $(COMP)/wubu_pic_interp.o $(COMP)/wubu_tgemm.o $(COMP)/wubu_isa_8051.o $(COMP)/wubu_8051_interp.o $(COMP)/wubu_isa_avr.o $(COMP)/wubu_avr_interp.o $(COMP)/wubu_isa_mips.o $(RT)/wubu_mips_interp.o $(COMP)/wubu_isa_ptx.o

# ── Runtime Objects ──────────────────────────────────────────────
RT_OBJS   = $(RT)/wubu_mp3.o $(RT)/wubu_secmon.o $(RT)/seccomp_registry.o $(RT)/wubu_gpu_backend.o $(RT)/wubu_container.o $(RT)/container/wubucontainer.o $(RT)/container/wubu_container_universal.o $(RT)/container/wubucontainer_registry.o $(RT)/wubu_exec.o $(RT)/wubu_exec_format.o $(RT)/wubu_exec_wasm.o $(RT)/wubu_exec_macho.o $(RT)/wubu_exec_dos.o $(RT)/wubu_dos_proc.o $(WUBU_DOS_EMU_OBJS) $(RT)/wubu_exec_container.o $(RT)/wubu_spawn.o $(RT)/wubu_fs_util.o $(RT)/wubu_vsl.o $(RT)/wubu_proton.o $(RT)/wubu_proton_api.o $(RT)/wubu_proton_dxvk.o  $(RT)/wubu_proton_dll.o $(RT)/wubu_proton_pe.o $(RT)/wubu_dxvk_conf.o $(RT)/styx_names.o $(RT)/styx_enc.o $(RT)/styx_serve.o $(RT)/styx_parse.o $(RT)/styx_fid.o $(RT)/styxfs_server.o $(RT)/styxfs_path.o $(RT)/styxfs_host.o $(RT)/styxfs_util.o $(RT)/styxfs_vfs.o $(RT)/styxfs_callbacks.o $(RT)/styxfs_posix.o $(RT)/wubu_arch.o $(RT)/wubu_ramdisk.o $(RT)/wubu_ramdisk_format.o $(RT)/wubu_guest_import.o $(RT)/wubu_proton2.o $(RT)/wubu_proton2_gpu.o $(RT)/wubu_proton2_device.o $(RT)/wubu_proton2_gamescope.o $(RT)/wubu_proton2_launch.o $(RT)/wubu_gc.o $(RT)/wubu_host_exec.o $(RT)/wubu_ct_bwrap.o $(RT)/wubu_ct_isolate.o $(RT)/ct_iso_seccomp.o $(RT)/ct_iso_cgroup.o $(RT)/ct_iso_ns.o $(RT)/wubu_image.o $(RT)/wubu_image_cache.o $(RT)/wubu_image_parse.o $(RT)/wubu_image_manifest.o $(RT)/wubu_image_ops.o $(RT)/wubu_image_names.o $(RT)/wubu_image_tar.o $(RT)/wubu_snapshot.o $(RT)/wubu_snapshot_diff.o $(RT)/wubu_snapshot_fs.o $(RT)/wubu_snapshot_copy.o $(RT)/wubu_snapshot_tag.o $(RT)/wubu_snapshot_gc.o $(RT)/wubu_snapshot_xport.o $(RT)/wubu_network.o $(RT)/wubu_wifi.o $(RT)/wubu_timesync.o $(RT)/wubu_network_fw.o $(RT)/wubu_network_svc.o $(RT)/wubu_network_cni.o $(RT)/wubu_network_wg.o $(RT)/wubu_network_ts.o $(RT)/wubu_network_dns.o $(RT)/wubu_network_qos.o $(RT)/wubu_network_create.o $(RT)/wubu_netlink.o $(RT)/wubu_archd_daemon.o $(RT)/wubu_archd_loop.o $(RT)/wubu_archd_svc.o $(RT)/wubu_archd_svc_super.o $(RT)/wubu_ns_bridge.o $(RT)/wubu_ns_fs.o $(RT)/wubu_ns_guests.o $(RT)/wubu_ns_ec.o $(RT)/wubu_ns_steaminput.o $(RT)/wubu_ns_steamrt.o $(RT)/wubu_ns_session.o $(RT)/wubu_ns_world.o $(RT)/wubu_ec_control.o $(RT)/wubu_steaminput.o $(RT)/wubu_steamrt.o $(RT)/wubu_session.o $(RT)/wubu_game_launch.o $(RT)/wubu_game_session.o $(RT)/wubu_agi_play.o $(RT)/wubu_ns_pkg.o $(RT)/wubu_pkg.o $(RT)/wubu_ns_snap.o $(RT)/wubu_bottle_lifecycle.o $(RT)/wubu_bottle_serialize.o $(RT)/wubu_bottle_io.o $(RT)/wubu_bottle_flatpak.o $(RT)/wubu_bottle_ops.o $(RT)/wubu_bottles_json.o $(RT)/wubu_bottles_fs.o $(RT)/wubu_archd_util.o $(RT)/wubu_archd_fs.o $(RT)/wubu_holyd.o $(RT)/wubu_holyd_session.o $(RT)/wubu_holyd_exec.o $(RT)/wubu_holyd_repl.o $(RT)/wubu_holyd_input.o $(RT)/wubu_holyd_window.o $(RT)/wubu_holyd_9p.o $(RT)/wubu_holyd_event.o $(RT)/wubu_holyd_save.o $(RT)/wubu_cap/wubu_cap_object.o $(RT)/wubu_cap/wubu_cap_token.o $(RT)/wubu_cap/wubu_cap_revoke.o $(RT)/wubu_cap/wubu_cap_handle.o $(RT)/wubu_bus.o $(RT)/wubu_xdg_autostart.o $(RT)/wubu_session_boot.o $(RT)/wubu_ns_background.o $(RT)/wubu_effect.o $(RT)/wubu_palette.o $(RT)/wubu_power_profile.o $(RT)/wubu_print.o $(RT)/wubu_firmware.o $(RT)/wubu_mirror.o $(RT)/wubu_userinfo.o $(RT)/wubu_libraries.o $(RT)/wubu_parental.o $(RT)/wubu_biometric.o $(RT)/wubu_priority.o $(RT)/wubu_crashcap.o $(RT)/wubu_spring.o $(RT)/wubu_slime.o $(RT)/wubu_rim.o $(RT)/wubu_ns_effect.o $(RT)/wubu_svc_socket.o $(RT)/wubu_logind.o $(RT)/wubu_auth.o $(RT)/wubu_session_daemon.o $(RT)/wubu_deskenv.o $(RT)/wubu_session_mgr.o $(RT)/wubu_kernel_xchg.o $(RT)/wubu_ns_kernels.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d.o $(RT)/wubu_spellbook.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_heap.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_cmd.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_pso.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_device.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_fence.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_swapchain.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_physdev.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_vkdev.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_renderpass.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_framebuffer.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_memory.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_descset.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_msaa.o $(SPELLS)/graphics/render/vkd3d/wubu_vkd3d_precache.o $(RT)/wubu_sdr.o $(RT)/wubu_sdr_relay.o $(RT)/wubu_sdr_session.o $(RT)/wubu_boot_attest_relay.o $(RT)/wubu_boot_attest_edr.o $(KERNEL)/wubu_attest.o $(SPELLS)/networking/aggregation/bootattest/wubu_boot_attest.o $(RT)/wubu_gvfs.o $(RT)/wubu_gvfs_path.o $(RT)/wubu_gvfs_mount.o $(RT)/wubu_pkgbuild.o $(RT)/wubu_aur.o $(RT)/wubu_hook.o $(RT)/wubu_dbus.o $(RT)/wubu_atspi.o $(RT)/wubu_atspi_tree.o $(RT)/wubu_doldoc.o $(RT)/wubu_redsea.o $(RT)/wubu_track.o $(RT)/wubu_vga.o $(RT)/wubu_pwcrypt.o $(RT)/wubu_pwpolicy.o $(RT)/wubu_account.o $(RT)/wubu_ntsync.o $(RT)/wubu_crc32.o $(RT)/wubu_str.o

# ── Shell Objects ────────────────────────────────────────────────
SHELL_OBJS = $(SHELL_DIR)/wubu_shell.o $(SHELL_DIR)/wubu_shell_history.o \
             $(SHELL_DIR)/wubu_shell_complete.o $(SHELL_DIR)/wubu_shell_exec.o

# ── Bear RL Objects ──────────────────────────────────────────────
BEAR_OBJS = $(BEAR)/bear_arena.o $(BEAR)/bear_env.o $(BEAR)/bear_env_npole.o $(BEAR)/bear_nn_policy.o $(BEAR)/bear_nn_value.o $(BEAR)/bear_nn_ckpt.o $(BEAR)/bear_ppo_traj.o $(BEAR)/bear_ppo_loss.o $(BEAR)/bear_ppo_trainer.o $(BEAR)/bear_opt.o $(BEAR)/bear_cudnn.o $(BEAR)/bear_cudnn_cublas.o $(BEAR)/bear_cudnn_cuda.o $(BEAR)/bear_vulkan_soft.o

# ── Audio Objects ─────────────────────────────────────────────────
AUDIO_OBJS = $(AUDIO)/wubu_audio.o $(AUDIO)/wubu_audio_chips.o $(AUDIO)/wubu_audio_furnace.o $(AUDIO)/wubu_audio_sf2.o $(AUDIO)/wubu_audio_daw.o $(AUDIO)/wubu_audio_engine.o

# ── Tools Objects ─────────────────────────────────────────────────
TOOLS_OBJS = $(TOOLS)/iso9660.o $(TOOLS)/weight_check.o $(TOOLS)/screenshot.o
