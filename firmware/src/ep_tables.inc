/* Attribute tables for one light endpoint. Included twice from ep_cfg.c with EPN = 0 and 1. */

static const zclAttrInfo_t CAT(identify_tbl, EPN)[] = {
    { ZCL_ATTRID_IDENTIFY_TIME,           ZCL_DATA_TYPE_UINT16, RW_, (u8 *)&g_eps[EPN].a.identifyTime },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16, R__, (u8 *)&zcl_attr_global_clusterRevision },
};

static const zclAttrInfo_t CAT(group_tbl, EPN)[] = {
    { ZCL_ATTRID_GROUP_NAME_SUPPORT,      ZCL_DATA_TYPE_BITMAP8, R__, (u8 *)&g_eps[EPN].a.groupNameSupport },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&zcl_attr_global_clusterRevision },
};

static const zclAttrInfo_t CAT(scene_tbl, EPN)[] = {
    { ZCL_ATTRID_SCENE_SCENE_COUNT,       ZCL_DATA_TYPE_UINT8,   R__, (u8 *)&g_eps[EPN].a.sceneCount },
    { ZCL_ATTRID_SCENE_CURRENT_SCENE,     ZCL_DATA_TYPE_UINT8,   R__, (u8 *)&g_eps[EPN].a.currentScene },
    { ZCL_ATTRID_SCENE_CURRENT_GROUP,     ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&g_eps[EPN].a.currentGroup },
    { ZCL_ATTRID_SCENE_SCENE_VALID,       ZCL_DATA_TYPE_BOOLEAN, R__, (u8 *)&g_eps[EPN].a.sceneValid },
    { ZCL_ATTRID_SCENE_NAME_SUPPORT,      ZCL_DATA_TYPE_BITMAP8, R__, (u8 *)&g_eps[EPN].a.sceneNameSupport },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&zcl_attr_global_clusterRevision },
};

static const zclAttrInfo_t CAT(onOff_tbl, EPN)[] = {
    { ZCL_ATTRID_ONOFF,                   ZCL_DATA_TYPE_BOOLEAN, R_P, (u8 *)&g_eps[EPN].a.onOff },
    { ZCL_ATTRID_GLOBAL_SCENE_CONTROL,    ZCL_DATA_TYPE_BOOLEAN, R__, (u8 *)&g_eps[EPN].a.globalSceneControl },
    { ZCL_ATTRID_ON_TIME,                 ZCL_DATA_TYPE_UINT16,  RW_, (u8 *)&g_eps[EPN].a.onTime },
    { ZCL_ATTRID_OFF_WAIT_TIME,           ZCL_DATA_TYPE_UINT16,  RW_, (u8 *)&g_eps[EPN].a.offWaitTime },
    { ZCL_ATTRID_START_UP_ONOFF,          ZCL_DATA_TYPE_ENUM8,   RW_, (u8 *)&g_eps[EPN].a.startUpOnOff },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION, ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&zcl_attr_global_clusterRevision },
};

static const zclAttrInfo_t CAT(level_tbl, EPN)[] = {
    { ZCL_ATTRID_LEVEL_CURRENT_LEVEL,          ZCL_DATA_TYPE_UINT8,   R_P, (u8 *)&g_eps[EPN].a.curLevel },
    { ZCL_ATTRID_LEVEL_REMAINING_TIME,         ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&g_eps[EPN].a.remainingTime },
    { ZCL_ATTRID_LEVEL_MIN_LEVEL,              ZCL_DATA_TYPE_UINT8,   R__, (u8 *)&g_eps[EPN].a.minLevel },
    { ZCL_ATTRID_LEVEL_MAX_LEVEL,              ZCL_DATA_TYPE_UINT8,   R__, (u8 *)&g_eps[EPN].a.maxLevel },
    { ZCL_ATTRID_LEVEL_OPTIONS,                ZCL_DATA_TYPE_BITMAP8, RW_, (u8 *)&g_eps[EPN].a.levelOptions },
    { ZCL_ATTRID_LEVEL_START_UP_CURRENT_LEVEL, ZCL_DATA_TYPE_UINT8,   RW_, (u8 *)&g_eps[EPN].a.startUpLevel },
    { ZCL_ATTRID_LEVEL_ON_OFF_TRANSITION_TIME, ZCL_DATA_TYPE_UINT16,  RW_, (u8 *)&g_eps[EPN].a.onOffTransition },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION,      ZCL_DATA_TYPE_UINT16,  R__, (u8 *)&zcl_attr_global_clusterRevision },
};

static const zclAttrInfo_t CAT(color_tbl, EPN)[] = {
    { ZCL_ATTRID_CURRENT_HUE,                           ZCL_DATA_TYPE_UINT8,    R_P, (u8 *)&g_eps[EPN].a.hue },
    { ZCL_ATTRID_CURRENT_SATURATION,                    ZCL_DATA_TYPE_UINT8,    R_P, (u8 *)&g_eps[EPN].a.sat },
    { ZCL_ATTRID_REMAINING_TIME,                        ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.colorRemainingTime },
    { ZCL_ATTRID_CURRENT_X,                             ZCL_DATA_TYPE_UINT16,   R_P, (u8 *)&g_eps[EPN].a.x },
    { ZCL_ATTRID_CURRENT_Y,                             ZCL_DATA_TYPE_UINT16,   R_P, (u8 *)&g_eps[EPN].a.y },
    { ZCL_ATTRID_COLOR_TEMPERATURE_MIREDS,              ZCL_DATA_TYPE_UINT16,   R_P, (u8 *)&g_eps[EPN].a.ct },
    { ZCL_ATTRID_COLOR_MODE,                            ZCL_DATA_TYPE_ENUM8,    R_P, (u8 *)&g_eps[EPN].a.colorMode },
    { ZCL_ATTRID_COLOR_OPTIONS,                         ZCL_DATA_TYPE_BITMAP8,  RW_, (u8 *)&g_eps[EPN].a.colorOptions },
    { ZCL_ATTRID_NUMBER_OF_PRIMARIES,                   ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_eps[EPN].a.numPrimaries },
    { ZCL_ATTRID_ENHANCED_CURRENT_HUE,                  ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.enhHue },
    { ZCL_ATTRID_ENHANCED_COLOR_MODE,                   ZCL_DATA_TYPE_ENUM8,    R__, (u8 *)&g_eps[EPN].a.enhColorMode },
    { ZCL_ATTRID_COLOR_LOOP_ACTIVE,                     ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_eps[EPN].a.loopActive },
    { ZCL_ATTRID_COLOR_LOOP_DIRECTION,                  ZCL_DATA_TYPE_UINT8,    R__, (u8 *)&g_eps[EPN].a.loopDir },
    { ZCL_ATTRID_COLOR_LOOP_TIME,                       ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.loopTime },
    { ZCL_ATTRID_COLOR_LOOP_START_ENHANCED_HUE,         ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.loopStartHue },
    { ZCL_ATTRID_COLOR_LOOP_STORED_ENHANCED_HUE,        ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.loopStoredHue },
    { ZCL_ATTRID_COLOR_CAPABILITIES,                    ZCL_DATA_TYPE_BITMAP16, R__, (u8 *)&g_eps[EPN].a.colorCaps },
    { ZCL_ATTRID_COLOR_TEMP_PHYSICAL_MIN_MIREDS,        ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.ctMin },
    { ZCL_ATTRID_COLOR_TEMP_PHYSICAL_MAX_MIREDS,        ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.ctMax },
    { ZCL_ATTRID_COUPLE_COLOR_TEMP_TO_LEVEL_MIN_MIREDS, ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&g_eps[EPN].a.ctCoupleMin },
    { ZCL_ATTRID_START_UP_COLOR_TEMPERATURE_MIREDS,     ZCL_DATA_TYPE_UINT16,   RW_, (u8 *)&g_eps[EPN].a.startUpCt },
    { ZCL_ATTRID_GLOBAL_CLUSTER_REVISION,               ZCL_DATA_TYPE_UINT16,   R__, (u8 *)&zcl_attr_global_clusterRevision },
};

/* Order matters: basic first (endpoint 11 only), colour last (left out in dimmer mode). */
static const zcl_specClusterInfo_t CAT(clusters, EPN)[] = {
    { ZCL_CLUSTER_GEN_BASIC,              MANUFACTURER_CODE_NONE, ARRAY_SIZE(basic_tbl),              basic_tbl,              zcl_basic_register,          app_basicCb },
    { ZCL_CLUSTER_GEN_IDENTIFY,           MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(identify_tbl, EPN)), CAT(identify_tbl, EPN), zcl_identify_register,       app_identifyCb },
    { ZCL_CLUSTER_GEN_GROUPS,             MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(group_tbl, EPN)),    CAT(group_tbl, EPN),    zcl_group_register,          NULL },
    { ZCL_CLUSTER_GEN_SCENES,             MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(scene_tbl, EPN)),    CAT(scene_tbl, EPN),    zcl_scene_register,          app_sceneCb },
    { ZCL_CLUSTER_GEN_ON_OFF,             MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(onOff_tbl, EPN)),    CAT(onOff_tbl, EPN),    zcl_onOff_register,          app_onOffCb },
    { ZCL_CLUSTER_GEN_LEVEL_CONTROL,      MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(level_tbl, EPN)),    CAT(level_tbl, EPN),    zcl_level_register,          app_levelCb },
    { ZCL_CLUSTER_LIGHTING_COLOR_CONTROL, MANUFACTURER_CODE_NONE, ARRAY_SIZE(CAT(color_tbl, EPN)),    CAT(color_tbl, EPN),    zcl_lightColorCtrl_register, app_colorCb },
};
