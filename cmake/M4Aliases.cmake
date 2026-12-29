# Map newer host names to the tested guest ABI. Keep imports in sync.
foreach(pair IN ITEMS
    "LuaTable_FindString_82228570=HashLookupByKey_82228570"
    "GameFace_LuaGetAttribute_82BB6CA0=ProcessAndHandleType_82BB6CA0"
    "GameFace_LuaGetElement_82BB68D8=ProcessAndHandleType3_82BB68D8"
    "GameFace_LuaSetAttribute_82BB7100=ProcessAndReadAndProcess_82BB7100"
    "GuiPresentation_RunLuaString_823F8908=ProcessAndVcallAndProcess16_823F8908"
    "GuiPresentation_RunLoadScripts_823FE988=ProcessAndProcessAndProcess21_823FE988"
    "IntMap_Find_822641F0=ProcessAndProcessAndProcess1124_822641F0"
    "Text_FromId_82301D40=ProcessAndProcessAndProcess1726_82301D40"
    "SaveManager_Reset_824EC530=sub_824EC530"
    "LuaSaveManager_SetSavingAsAllowed_824EC748=sub_824EC748"
    "LuaTiming_SetTimeAsStopped_8249A910=sub_8249A910"
    "OptionsControls_Construct_828D9110=sub_828D9110"
    "OptionsControls_Populate_828D9268=sub_828D9268"
    "OptionsControls_SetFocus_828D92F0=sub_828D92F0"
    "OptionsControls_FillInvertAim_828D93A0=sub_828D93A0"
    "OptionsControls_LoadSettings_828D9490=sub_828D9490"
    "OptionsControls_Accept_828D9658=sub_828D9658"
    "OptionsControls_HandleInput_828D9850=sub_828D9850"
    "CameraManager_DispatchGameAction_8244E7B8=sub_8244E7B8"
    "AimRanged_Update_827B4450=sub_827B4450"
    "LuaPlayer_HasPlayerMode_821AA740=sub_821AA740"
    "Player_HasMode_821E8870=sub_821E8870"
    "LuaPlayer_IsCameraLookInverted_822D34E0=sub_822D34E0"
    "Player_Serialize_823CA178=sub_823CA178"
    "Picker_SetHighlighted_82886558=sub_82886558"
    "OptionsPage_MoveFocus_828D8FF0=sub_828D8FF0"
)
    string(REPLACE "=" "=__imp__" imported "${pair}")
    target_compile_definitions(fable_2 PRIVATE "${pair}" "__imp__${imported}")
endforeach()
