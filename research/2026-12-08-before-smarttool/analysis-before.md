# Snapshot analysis (read-only copy)

## Schema
- table: configs
- table: global_config
- table: key_map_aux_setting
- table: key_map_configs_cache_official
- table: key_map_screenshot
- table: migrate_status_tb
- table: sqlite_sequence

## Table columns
- configs: id, key, value, encrypt, json_data
- migrate_status_tb: migrate_status, migrate_update_time, migrate_count, migrate_path, device_id, migrate_folder_rename, migrate_folder_name_fix
- global_config: pkg_name, split_screen_background_url, update_time
- key_map_aux_setting: pkg_name, tips, remark, opacity, mode_map, preview_window, preview_window_opacity, color_area, animation, preview_window_conflict, enable_animation, last_known_visibility_mode
- key_map_configs_cache_official: id, key, value0, value1, value2, value3, value4
- key_map_screenshot: pkg_name, mode_id, solution_id, pic

## Trigger details

## configs rows for com.activision.callofduty.shooter
- `androws.com.activision.callofduty.shooter.fetcher.cache.app_detail` -> 301 chars: {"app_name":"Call of Duty: Mobile","developer":"","downloader_icon":"https://s.syzs.qq.com/syzs_cms/202111/1fkjoohid0.rhmdupgiad8.webp","editor_intro":"","game_type":1,"icon":"https://s.syzs.qq.com/syzs_cms/202111/1fkjoohid0.rhmdupgiad8.webp","pkg_name":"com.activision.callofduty.shooter","size":"0"…
- `androws.com.activision.callofduty.shooter.host_config` -> 362 chars: {"tp":true,"report_notification":false,"auto_fullscreen":false,"follow_screen_aspect_ratio":false,"is_use_automatic_resolution":1,"rotation":0,"default_frame_rate":120,"maximum_frame_rate":240,"function_config":{"functionbar_config":{"items":[104,108,206,215]}},"red_point_config":{"local":[{"id":230…
- `androws.com.activision.callofduty.shooter.guest_config` -> 156 chars: {"GPU_PSS":{"I":["ETC","ASTC"]},"multipane":{"enable":"false","orientation":"landscape"},"softvideo":true,"GL_EXTENSIONS_ADD":"ANDROID_EMU_opt_gl_flags_v1"}
- `androws.com.activision.callofduty.shooter.global_config` -> 2 chars: {}
- `androws.com.activision.callofduty.shooter.default.key_mapping` -> 0 chars: 
- `androws.com.activision.callofduty.shooter.smk` -> 30587 chars: <root><item pkgname="com.activision.callofduty.shooter" >
<Tex id="10001" width="1024" height="1024" max_bufsize="20480" c1="1549548544" c2="8150108" cut_width="100" cut_height="100" path="1923084671"
	comm="开关门"/>
<Tex id="10002" width="1024" height="1024" max_bufsize="20480" c1="1193425920" c2="14…
- `androws.com.activision.callofduty.shooter.local_user_config` -> 369 chars: {"app_close_action_set":{"close_action":0,"is_popup_inquire":true},"aspect_ratio":100,"is_toolbar_open":false,"landscape_render_wnd_size":[741,416],"landscape_size":[-1,-1],"monitor_dpi":1.0,"monitor_size":[1280,976],"orientation":0,"portrait_render_wnd_size":[-1,-1],"portrait_size":[-1,-1],"special…
- `androws.com.activision.callofduty.shooter.key_map.scenes_config` -> 13 chars: {"scenes":[]}

## configs rows: androws.* (all)
- `androws.com.activision.callofduty.shooter.default.key_mapping` -> 0 chars
- `androws.com.activision.callofduty.shooter.fetcher.cache.app_detail` -> 301 chars
- `androws.com.activision.callofduty.shooter.global_config` -> 2 chars
- `androws.com.activision.callofduty.shooter.guest_config` -> 156 chars
- `androws.com.activision.callofduty.shooter.host_config` -> 362 chars
- `androws.com.activision.callofduty.shooter.key_map.scenes_config` -> 13 chars
- `androws.com.activision.callofduty.shooter.local_user_config` -> 369 chars
- `androws.com.activision.callofduty.shooter.smk` -> 30587 chars
- `androws.com.android.camera2.default.key_mapping` -> 0 chars
- `androws.com.android.camera2.global_config` -> 2 chars
- `androws.com.android.camera2.guest_config` -> 0 chars
- `androws.com.android.camera2.host_config` -> 218 chars
- `androws.com.android.camera2.smk` -> 0 chars
- `androws.com.tencent.androws.default.key_mapping` -> 0 chars
- `androws.com.tencent.androws.global_config` -> 220 chars
- `androws.com.tencent.androws.guest_config` -> 11061 chars
- `androws.com.tencent.androws.host_config` -> 218 chars
- `androws.com.tencent.androws.smk` -> 0 chars
- `androws.com.tencent.launcher.default.key_mapping` -> 0 chars
- `androws.com.tencent.launcher.global_config` -> 2 chars
- `androws.com.tencent.launcher.guest_config` -> 0 chars
- `androws.com.tencent.launcher.host_config` -> 251 chars
- `androws.com.tencent.launcher.local_user_config` -> 67 chars
- `androws.com.tencent.launcher.smk` -> 0 chars
- `androws.sdid` -> 119 chars

## key_map_configs_cache_official rows mentioning CODM
count = 6

- `offcial_config2.com.activision.callofduty.shooter` | 0 chars | SwitchOperation=0 | value1=14156 chars
- `lastmodeid.unlogin.com.activision.callofduty.shooter` | 2 chars | SwitchOperation=0 | value1=0 chars
- `keymap_mode.unlogin.com.activision.callofduty.shooter.13` | 314 chars | SwitchOperation=0 | value1=0 chars
    lastSolutionId=1796750563333 type={'id': '1796750563333', 'type': 0} modeId=13
    sol 1796750563333: name='Smart key layout' sourceType=1
- `offcial_keymap_data2.com.activision.callofduty.shooter.13.28` | 28988 chars | SwitchOperation=94 | value1=3 chars
- `recentlyused_mode.com.activision.callofduty.shooter` | 17 chars | SwitchOperation=0 | value1=0 chars
- `keymap_data.unlogin.com.activision.callofduty.shooter.13.1796750563333` | 29374 chars | SwitchOperation=94 | value1=0 chars

## All key_map_configs_cache_official rows (non-CODM too, keys only)
- `keymap_data.unlogin.com.activision.callofduty.shooter.13.1796750563333`
- `keymap_mode.unlogin.com.activision.callofduty.shooter.13`
- `lastmodeid.unlogin.com.activision.callofduty.shooter`
- `offcial_config2.com.activision.callofduty.shooter`
- `offcial_keymap_data2.com.activision.callofduty.shooter.13.28`
- `recentlyused_mode.com.activision.callofduty.shooter`

## Flatness per user blob
- `keymap_data.unlogin.com.activision.callofduty.shooter.13.1796750563333`: 29374 chars, SwitchOperation=94

## smk.conf
- 30984 chars, 196 Tex ids
- Tex 10004: PRESENT
- Tex 10046: PRESENT
- Tex 30004: absent
- Tex 30046: PRESENT
- Tex id range: [10001, 10002, 10003, 10004, 10005] … [30153, 30154, 30156, 30157, 30158]

## androws.conf DNS
- dns = ["114.114.114.114","119.29.29.29"]

## Secrets check
- This report contains no device identifiers (scrubbed by design).
