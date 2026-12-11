# Deep dive: the new keymap system

## Full keymap_mode JSON (mode 13)
```json
{
  "lastSolutionId": "1796750563333",
  "lastSolutionIdType": {
    "id": "1796750563333",
    "type": 0
  },
  "modeId": 13,
  "solutions": {
    "1796750563333": {
      "inputType": 1,
      "level": 0,
      "solutionId": "1796750563333",
      "solutionName": "Smart key layout",
      "sourceDesc": {
        "last_badge_version_id": "223",
        "solutionId": "28",
        "sourceType": 1,
        "versionId": "223"
      }
    }
  }
}
```

## lastmodeid / recentlyused raw
- `lastmodeid.unlogin.com.activision.callofduty.shooter` = '13'
- `recentlyused_mode.com.activision.callofduty.shooter` = '{"13":1796753765}'

## SwitchOperation rules in the USER blob (mode 13)
- total SwitchOperation tags: 94
- TextureId references (top 20): []
- first 3 SwitchOperation tags:
```xml
<SwitchOperation Description="导弹齐射" EnableSwitch="MissileVolley" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.944531" Point_Y="0.506944"/>
```
```xml
<SwitchOperation Description="下飞" EnableSwitch="FlyDown" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.774653" Point_Y="0.843827" HideTips="1"/>
```
```xml
<SwitchOperation Description="影刃" EnableSwitch="ShadowBlade" DisableSwitch="InSetUp|Diamond1|Diamond2|Diamond3|Diamond4|HangUp|ReturnSetUp|Knife2" Point_X="0.874219" Point_Y="0.541667" HideTips="1"/>
```

## User blob envelope (head, scrubbed of long values)
```xml
<KeyMapSolution SolutionID="{&quot;id&quot;:&quot;28&quot;,&quot;type&quot;:1}" SolutionName="Smart key layout" InputType="1" SilentUpdate="0">
<KeyMapping ItemName="Right Mouse Button" Point_X="0.874219" Point_Y="0.541667" Description="Right Click to ADS" Remark="" PreviewId="24356677" MiniVisiable="false" MiniDisable="false" ShowOnLockAsciiCode="192" LocationType="0" ColorType="0" WidthRatio="0.000000" HeightRatio="0.000000" AsciiCode="-2">
<SwitchOperation Description="导弹齐射" EnableSwitch="MissileVolley" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.944531" Point_Y="0.506944"/>
<SwitchOperation Description="下飞" EnableSwitch="FlyDown" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.774653" Point_Y
```

## Official blob envelope (mode 13 / sol 28)
```xml
<KeyMapping ItemName="右键" Point_X="0.874219" Point_Y="0.541667" Description="Right Click to ADS" Remark="" PreviewId="24356677" MiniVisiable="false" MiniDisable="false" ShowOnLockAsciiCode="192" LocationType="0" ColorType="0" WidthRatio="0.000000" HeightRatio="0.000000" AsciiCode="-2">
<SwitchOperation Description="导弹齐射" EnableSwitch="MissileVolley" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.944531" Point_Y="0.506944"/>
<SwitchOperation Description="下飞" EnableSwitch="FlyDown" DisableSwitch="XBtn|MapOpenFlag|InSetUp|BreastPatting|ReturnSetUp|Knife2|SkillX" Point_X="0.774653" Point_Y="0.843827" HideTips="1"/>
<SwitchOperation Description="影刃" EnableSwitch="ShadowBlade" DisableSwitch="InSetUp|Diamond1|Diamond2|Diamond3|Diamond4|HangUp|ReturnSet
```
- official SwitchOperation count: 94

## offcial_config2 jump table
- 147 <Switch> entries, ModeIDs referenced: ['13', '2220', '2221']
- first 6 switches:
```xml
<Switch Name="DoorOpen" TextureId="1" Comment="开关门" IdentificationId="">
```
```xml
<Switch Name="GetIntoCar" TextureId="2" Comment="上车驾驶" IdentificationId="">
```
```xml
<Switch Name="GetOutCar" TextureId="3" Comment=" 下车" IdentificationId="">
```
```xml
<Switch Name="ByCar" TextureId="6" Comment="乘车" IdentificationId="">
```
```xml
<Switch Name="Whistle" TextureId="7" Comment="鸣笛" IdentificationId="">
```
```xml
<Switch Name="ClickPickupDown" TextureId="8" Comment="点开捡物" IdentificationId="">
```

## key_map_aux_setting
- pkg_name='com.activision.callofduty.shooter', tips=0, remark=1, opacity=None, mode_map=0, preview_window=None, preview_window_opacity=None, color_area=1, animation=1, preview_window_conflict=None, enable_animation=None, last_known_visibility_mode=None

## global_config
- pkg='com.tencent.androws' url='https://static.pc.yyb.qq.com/wupload/xy/yyb_management_system/aRdgyNhP.png'

## configs encrypt/json_data flags
- id=1 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.fetcher.cache.app_detail
- id=55 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.host_config
- id=56 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.guest_config
- id=57 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.global_config
- id=58 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.default.key_mapping
- id=59 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.smk
- id=76 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.local_user_config
- id=77 encrypt=0 has_json=1 key=androws.com.activision.callofduty.shooter.key_map.scenes_config

## key_map_screenshot
- com.activision.callofduty.shooter mode=13 sol=1796750563333 pic=62836B

## sqlite_sequence
- configs: 77
- key_map_configs_cache_official: 17

## smk.conf Tex ids grouped
- 196 unique ids: primary=148, 30xxx=48
- sample comm labels: 10001=开关门, 10002=上车驾驶, 10003=下车, 10004=大厅邮箱, 10005=捡物的x, 10006=乘车, 10007=鸣笛, 10008=点开捡物, 10009=无畏战士（团队模式）, 10010=求助
