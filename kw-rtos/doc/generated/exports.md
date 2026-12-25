<!-- Generated: scripts/kwsize.py exports --md (target doc-sizes). Do not edit. -->
# Exports of modhost (cortex-m3): 273 of the 273 that the image has

| group | owner | names | table | functions | only for modules |
|---|---|---:|---:|---:|---:|
| kernel | arch-locks | 37 | 296 | 2232 | 1084 |
| ipc | arch-locks | 28 | 224 | 2638 | 2028 |
| libc | tree-build | 16 | 128 | 516 | 254 |
| libgcc64 | tree-build | 1 | 8 | 0 | 0 |
| libgcc64s | tree-build | 1 | 8 | 0 | 0 |
| device | dt-driver-model | 6 | 48 | 288 | 288 |
| device_drv | dt-driver-model | 20 | 160 | 882 | 132 |
| clock | bus-class | 1 | 8 | 6 | 6 |
| clock_drv | bus-class | 4 | 32 | 30 | 30 |
| timer | bus-class | 6 | 48 | 212 | 206 |
| timer_drv | bus-class | 1 | 8 | 4 | 4 |
| serial | bus-class | 11 | 88 | 950 | 950 |
| serial_drv | bus-class | 8 | 64 | 408 | 10 |
| i2c | bus-class | 14 | 112 | 1128 | 842 |
| i2c_drv | bus-class | 10 | 80 | 544 | 4 |
| spi | bus-class | 6 | 48 | 314 | 204 |
| spi_drv | bus-class | 4 | 32 | 38 | 4 |
| spmi | bus-class | 11 | 88 | 462 | 462 |
| spmi_drv | bus-class | 4 | 32 | 28 | 4 |
| dma | dma | 8 | 64 | 878 | 142 |
| dma_drv | dma | 4 | 32 | 92 | 4 |
| mmc | emmc | 6 | 48 | 428 | 428 |
| mmc_drv | emmc | 6 | 48 | 242 | 4 |
| flash | bus-class | 6 | 48 | 74 | 74 |
| flash_prot | bus-class | 4 | 32 | 64 | 64 |
| flash_sec | bus-class | 4 | 32 | 72 | 72 |
| flash_cmd | bus-class | 1 | 8 | 14 | 14 |
| flash_drv | bus-class | 1 | 8 | 4 | 4 |
| watchdog | bus-class | 7 | 56 | 68 | 68 |
| watchdog_drv | bus-class | 2 | 16 | 32 | 4 |
| fs | file system | 18 | 144 | 1124 | 350 |
| text | native-apps | 5 | 40 | 866 | 154 |
| shell | shell | 4 | 32 | 246 | 52 |
| module | modules-symbols | 4 | 32 | 238 | 0 |
| boot | boot-firmware | 1 | 8 | 16 | 0 |
| app | the application of the firmware | 3 | 24 | 56 | 56 |
| all |  | 273 | 2184 | 15194 | 8002 |

What only these functions call: 3730 bytes more.
The load image is 14096 bytes larger than with an empty table.

- **kernel**: `kw_atomic_cas_val` 28, `kw_atomic_load` 4, `kw_atomic_rmw` 30, `kw_cond_broadcast` 44, `kw_cond_init` 10, `kw_cond_signal` 38, `kw_cond_wait` 192, `kw_evt_clear` 26, `kw_evt_init` 22, `kw_evt_set` 174, `kw_evt_wait` 204, `kw_irq_lock` 8, `kw_irq_unlock` 10, `kw_is_in_isr` 12, `kw_mutex_init` 20, `kw_mutex_lock` 96, `kw_mutex_unlock` 128, `kw_sem_give` 58, `kw_sem_init` 38, `kw_sem_take` 56, `kw_spin_lock` 8, `kw_spin_unlock` 10, `kw_thread_create` 260, `kw_thread_exit` 52, `kw_thread_join` 112, `kw_thread_notify` 60, `kw_thread_notify_wait` 132, `kw_thread_self` 12, `kw_thread_sleep` 48, `kw_thread_yield` 44, `kw_tick_get` 32, `kw_timer_init` 30, `kw_timer_start` 72, `kw_timer_status_get` 24, `kw_timer_status_sync` 76, `kw_timer_stop` 32, `kw_uptime_ms` 30
- **ipc**: `kw_heap_add` 128, `kw_heap_alloc` 244, `kw_heap_alloc_aligned` 156, `kw_heap_free` 50, `kw_heap_info` 156, `kw_heap_init` 36, `kw_heap_overhead` 4, `kw_heap_realloc` 94, `kw_heap_resize` 236, `kw_msgq_count` 18, `kw_msgq_init` 82, `kw_msgq_peek` 48, `kw_msgq_purge` 80, `kw_msgq_recv` 216, `kw_msgq_send` 232, `kw_pipe_init` 62, `kw_pipe_read` 206, `kw_pipe_write` 208, `kw_pool_alloc` 32, `kw_pool_free` 30, `kw_pool_init` 78, `kw_queue_append` 6, `kw_queue_get` 152, `kw_queue_init` 24, `kw_queue_is_empty` 14, `kw_queue_peek` 18, `kw_queue_prepend` 6, `kw_queue_remove` 22
- **libc**: `atoi` 8, `memchr` 22, `memcmp` 30, `memcpy` 50, `memmove` 102, `memset` 44, `strchr` 18, `strcmp` 8, `strcpy` 20, `strlen` 16, `strncmp` 32, `strncpy` 44, `strnlen` 20, `strrchr` 22, `strtol` 48, `strtoul` 32
- **libgcc64**: `__aeabi_uldivmod` 0
- **libgcc64s**: `__aeabi_ldivmod` 0
- **device**: `kw_dev_error` 8, `kw_dev_find_class` 72, `kw_dev_get_from` 116, `kw_dev_is_ready` 12, `kw_dev_put_from` 74, `kw_dev_state` 6
- **device_drv**: `kw_arch_busy_wait` 28, `kw_dma_map` 46, `kw_dma_ram_ok` 80, `kw_driver_register` 6, `kw_driver_unregister` 6, `kw_drv_can_block` 52, `kw_drv_sleep` 84, `kw_drv_wait` 164, `kw_drv_wait_prepare` 64, `kw_drv_wake` 18, `kw_guard_dest` 44, `kw_guard_record` 16, `kw_guard_trip` 64, `kw_reg_poll16` 48, `kw_reg_poll32` 40, `kw_reg_poll8` 40, `kw_reg_read_rep32` 36, `kw_reg_read_rep8` 16, `kw_reg_write_rep32` 14, `kw_reg_write_rep8` 16
- **clock**: `kw_clkdev_get_rate` 6
- **clock_drv**: `kw_clkdev_disable` 6, `kw_clkdev_enable` 6, `kw_clkdev_set_rate` 14, `kw_clock_driver_register` 4
- **timer**: `kw_hwtimer_cancel_alarm` 6, `kw_hwtimer_get_freq` 6, `kw_hwtimer_read` 6, `kw_hwtimer_set_alarm` 30 (= kw_timer_mod_set_alarm), `kw_hwtimer_set_periodic` 40 (= kw_timer_mod_set_periodic), `kw_hwtimer_us_to_counts` 124
- **timer_drv**: `kw_timer_driver_register` 4
- **serial**: `kw_console_dev` 8, `kw_serial_configure` 150, `kw_serial_flush` 122, `kw_serial_get_config` 44, `kw_serial_get_stats` 50, `kw_serial_read` 258, `kw_serial_rx_avail` 4, `kw_serial_set_rx_callback` 6, `kw_serial_write` 120, `kw_serial_write_polled` 100, `kw_serial_write_text` 88
- **serial_drv**: `kw_serial_driver_register` 4, `kw_serial_port_init` 86, `kw_serial_port_resume` 42, `kw_serial_port_stop` 54, `kw_serial_rx_service` 190, `kw_serial_rx_start` 4, `kw_serial_tx_service` 26, `kw_serial_tx_start` 2
- **i2c**: `kw_i2c_lock` 46, `kw_i2c_read` 38, `kw_i2c_recover` 40, `kw_i2c_set_speed` 34, `kw_i2c_set_timeout` 44, `kw_i2c_target_cut` 72, `kw_i2c_target_get_stats` 40, `kw_i2c_target_register` 314, `kw_i2c_target_reply` 188, `kw_i2c_target_unregister` 28, `kw_i2c_transfer` 178, `kw_i2c_unlock` 4, `kw_i2c_write` 40, `kw_i2c_write_read` 62
- **i2c_drv**: `kw_i2c_bus_init` 60, `kw_i2c_bus_lock` 10, `kw_i2c_bus_unlock` 6, `kw_i2c_driver_register` 4, `kw_i2c_target_end` 104, `kw_i2c_target_init` 56, `kw_i2c_target_rx_block` 62, `kw_i2c_target_start` 112, `kw_i2c_target_suspend` 60, `kw_i2c_target_tx_block` 70
- **spi**: `kw_spi_lock` 46, `kw_spi_mem` 56, `kw_spi_mem_held` 60, `kw_spi_transfer` 68, `kw_spi_transfer_held` 80, `kw_spi_unlock` 4
- **spi_drv**: `kw_spi_bus_init` 18, `kw_spi_bus_lock` 10, `kw_spi_bus_unlock` 6, `kw_spi_driver_register` 4
- **spmi**: `kw_spmi_command` 60, `kw_spmi_ext_read` 32, `kw_spmi_ext_write` 32, `kw_spmi_extl_read` 32, `kw_spmi_extl_write` 32, `kw_spmi_read` 18, `kw_spmi_reg0_write` 46, `kw_spmi_reg_read` 30, `kw_spmi_reg_write` 40, `kw_spmi_update` 122, `kw_spmi_write` 18
- **spmi_drv**: `kw_spmi_bus_init` 8, `kw_spmi_bus_lock` 10, `kw_spmi_bus_unlock` 6, `kw_spmi_driver_register` 4
- **dma**: `kw_dma_burst` 42, `kw_dma_poll` 74, `kw_dma_release` 64, `kw_dma_request` 134, `kw_dma_start` 362, `kw_dma_status` 68, `kw_dma_stop` 60, `kw_dma_wait` 74
- **dma_drv**: `kw_dma_busy` 38, `kw_dma_complete` 24, `kw_dma_driver_register` 4, `kw_dma_id4` 26
- **mmc**: `kw_emmc_get_ext_csd` 76, `kw_emmc_get_info` 106, `kw_emmc_get_status` 74, `kw_emmc_read` 68, `kw_emmc_sync` 34, `kw_emmc_write` 70
- **mmc_drv**: `kw_emmc_attach` 156, `kw_emmc_detach` 18, `kw_mmc_driver_register` 4, `kw_mmc_host_init` 28, `kw_mmc_host_lock` 30, `kw_mmc_host_unlock` 6
- **flash**: `kw_flash_erase` 14, `kw_flash_geometry` 6, `kw_flash_info` 6, `kw_flash_read` 12, `kw_flash_uid` 14, `kw_flash_write` 22
- **flash_prot**: `kw_flash_protect` 14, `kw_flash_protection` 14, `kw_flash_seal` 14, `kw_flash_sreg` 22
- **flash_sec**: `kw_flash_sec_erase` 14, `kw_flash_sec_read` 22, `kw_flash_sec_unlock` 14, `kw_flash_sec_write` 22
- **flash_cmd**: `kw_flash_cmd` 14
- **flash_drv**: `kw_flash_driver_register` 4
- **watchdog**: `kw_wdt_feed` 6, `kw_wdt_get_timeout` 12, `kw_wdt_set_timeout` 6, `kw_wdt_start` 6, `kw_wdt_status` 12, `kw_wdt_stop` 14, `kw_wdt_time_left` 12
- **watchdog_drv**: `kw_watchdog_driver_register` 4, `kw_wdt_trial_hold` 28
- **fs**: `kw_fs_close` 40, `kw_fs_closedir` 40, `kw_fs_mkdir` 34, `kw_fs_open` 140, `kw_fs_opendir` 90, `kw_fs_read` 88, `kw_fs_read_file` 60, `kw_fs_readdir` 136, `kw_fs_remove` 34, `kw_fs_rename` 38, `kw_fs_root` 12, `kw_fs_seek` 48, `kw_fs_size` 40, `kw_fs_stat` 86, `kw_fs_sync` 40, `kw_fs_usage` 60, `kw_fs_write` 74, `kw_fs_write_file` 64
- **text**: `kw_err_text` 36, `kw_snprintf` 26, `kw_vfmt` 676, `kw_vprint` 60, `kw_vsnprintf` 68
- **shell**: `kw_shell_printf` 52, `kw_shell_puts` 26, `kw_shell_register` 116, `kw_shell_unregister` 52
- **module**: `kw_app_exit` 48 (= kw_mod_exit), `kw_mod_free_bytes` 12, `kw_mod_list` 108, `kw_mod_ref` 70
- **boot**: `kw_boot_info` 16
- **app**: `demo_dev_register` 24, `demo_dev_unregister` 20, `demo_report` 12
