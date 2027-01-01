#pragma once

#define WEAK __declspec(selectany)

namespace game
{
	/***************************************************************
	 * Functions
	 **************************************************************/

	WEAK symbol<void(int type, VariableUnion u)> AddRefToValue{0x140315830, 0x1403F1F20};
	WEAK symbol<void(unsigned int id)> AddRefToObject{0, 0x1403F1F10};
	WEAK symbol<unsigned int(unsigned int id)> AllocThread{0, 0x1403F2270};
	WEAK symbol<void(int type, VariableUnion u)> RemoveRefToValue{0x140317340, 0x1403F3A50};
	WEAK symbol<void(unsigned int id)> RemoveRefToObject{0x140317230, 0x1403F3940};

	WEAK symbol<void(void*, void*)> AimAssist_AddToTargetList{0, 0x140001730};

	WEAK symbol<void(unsigned int weapon, bool isAlternate, char* output, unsigned int maxStringLen)> BG_GetWeaponNameComplete{0x0, 0x140165580};

	WEAK symbol<void(errorParm code, const char* message, ...)> Com_Error{0x1402F7570, 0x1403CE480};
	WEAK symbol<void()> Com_Frame_Try_Block_Function{0x1402F7E10, 0x1403CEF30};
	WEAK symbol<CodPlayMode()> Com_GetCurrentCoDPlayMode{0, 0x1404C9690};
	WEAK symbol<void(const char* message, const char* titleKey)> Com_SetErrorMessage{0, 0x1403D0EF0};
	WEAK symbol<void(float, float, int)> Com_SetSlowMotion{0, 0x1403D19B0};
	WEAK symbol<void()> Com_Quit_f{0x1402F9390, 0x1403D08C0};
	WEAK symbol<void(const char* finalmsg)> Com_Shutdown{0x0, 0x1403D1BF0};

	WEAK symbol<void(const char* cmdName, void (), cmd_function_s* allocedCmd)> Cmd_AddCommandInternal{0x1402EDDB0, 0x1403AF2C0};
	WEAK symbol<void(int localClientNum, int controllerIndex, const char* text)> Cmd_ExecuteSingleCommand{0x1402EE350, 0x1403AF900};
	WEAK symbol<void(int index)> Cmd_RemoveCommand{0x1402EE910, 0x1403AFEF0};
	WEAK symbol<void(const char* text_in)> Cmd_TokenizeString{0x1402EEA30, 0x1403B0020};
	WEAK symbol<void()> Cmd_EndTokenizeString{0x1402EE000, 0x1403AF5B0};
	WEAK symbol<int(char* dest, int size, const char* fmt, ...)> Com_sprintf{0x140378E30, 0x1404C97B0};

	WEAK symbol<void(const char* message)> Conbuf_AppendText{0x14038F220, 0x1404D9040};

	WEAK symbol<char*(int start)> ConcatArgs{0x14021A7E0, 0x1402E9670};

	WEAK symbol<void(int localClientNum, void (*)(int localClientNum))> Cbuf_AddCall{0x1402ED820, 0x1403AECF0};
	WEAK symbol<void(int localClientNum, const char* text)> Cbuf_AddText{0x1402ED890, 0x1403AED70};
	WEAK symbol<void(int localClientNum, int controllerIndex, const char* buffer, void (int, int, const char*))> Cbuf_ExecuteBufferInternal{0x1402ED9A0, 0x1403AEE80};

	WEAK symbol<bool()> CL_IsCgameInitialized{0x140136560, 0x1401FD510};
	WEAK symbol<void(int localClientNum, const char* string)> CL_ForwardCommandToServer{0x0, 0x14020B310};
	WEAK symbol<void(int localClientNum)> CL_WritePacket{0x0, 0x1402058F0};
	WEAK symbol<void(int localClientNum)> CL_Disconnect{0x0, 0x140209EC0};

	WEAK symbol<void(int localClientNum, const char* message)> CG_GameMessage{0x1400EE500, 0x1401A3050};
	WEAK symbol<void(int localClientNum, /*mp::cg_s**/void* cg, const char* dvar, const char* value)> CG_SetClientDvarFromServer{0, 0x1401BF0A0};

	WEAK symbol<void(XAssetType type, void (*func)(XAssetHeader, void*), void* inData, bool includeOverride)> DB_EnumXAssets_FastFile{0x14017D7C0, 0x14026EC10};
	WEAK symbol<void(XAssetType type, void(*func)(XAssetHeader, void*), const void* inData, bool includeOverride)> DB_EnumXAssets_Internal{0x14017D830, 0x14026EC80};
	WEAK symbol<XAssetEntry*(XAssetType type, const char* name)> DB_FindXAssetEntry{0x14017DBD0, 0x14026F020};
	WEAK symbol<unsigned int(int challengeId)> LiveStorage_GetChallengeRewardItem{0, 0x1403BAC90};
	WEAK symbol<unsigned int(unsigned int rarity, int currency)> LootConfig_GetRedeemValue{0, 0x140353C00};
	WEAK symbol<BOOL()> LootService_IsEnabled{0, 0x140074820};
	WEAK symbol<void(int controllerIndex, int package, int eventType, bool showCard)> LootService_PresentSupplyPackage{0, 0x1400767A0};
	WEAK symbol<bool(int controllerIndex, int task, bool onlyKnownDrops)> Inventory_FetchDrops{0, 0x1400686F0};
	WEAK symbol<void()> Inventory_SendWaitingRequests{0, 0x14006D450};
	WEAK symbol<const char*(const StringTable* table, int comparisonColumn, const char* value, int valueColumn)> StringTable_Lookup{0, 0x1404B90C0};
	WEAK symbol<XAssetHeader(XAssetType type, const char *name, int allowCreateDefault)> DB_FindXAssetHeader{0x14017DCA0, 0x14026F0F0};
	WEAK symbol<const char*(const XAsset* asset)> DB_GetXAssetName{0x140151C00, 0x140240DD0};
	WEAK symbol<int(XAssetType type)> DB_GetXAssetTypeSize{0x140151C20, 0x140240DF0};
	WEAK symbol<void(XZoneInfo* zoneInfo, unsigned int zoneCount, DBSyncMode syncMode)> DB_LoadXAssets{0x14017FB20, 0x140270F30};
	WEAK symbol<int(XAssetType type, const char* name)> DB_XAssetExists{0x140182190, 0x1402750F0};
	WEAK symbol<int(XAssetType type, const char* name)> DB_IsXAssetDefault{0x14017EEF0, 0x140270320};
	WEAK symbol<int(const RawFile* rawfile)> DB_GetRawFileLen{0x14017E890, 0x14026FCC0};
	WEAK symbol<void(const RawFile* rawfile, char* buf, int size)> DB_GetRawBuffer{0x14017E750, 0x14026FB90};
	WEAK symbol<char*(const char* filename, char* buf, int size)> DB_ReadRawFile{0x140180E30, 0x140273080};
	WEAK symbol<int(XAssetType type, void** assets, int maxCount)> DB_GetAllXAssetOfType_FastFile{0x0, 0x14026F970};

	WEAK symbol<dvar_t*(const char* name)> Dvar_FindVar{0x140370860, 0x1404BF8B0};
	WEAK symbol<void(const dvar_t* dvar)> Dvar_ClearModified{0x140370700, 0x1404BF690};
	WEAK symbol<void(char* buffer, int index)> Dvar_GetCombinedString{0x1402FB590, 0x1403D3290};
	WEAK symbol<bool(const char* name)> Dvar_IsValidName{0x140370CB0, 0x1404BFF70};
	WEAK symbol<void(dvar_t* dvar, DvarSetSource source)> Dvar_Reset{0x140372950, 0x1404C1DB0};
	WEAK symbol<void(const char* dvar, const char* buffer)> Dvar_SetCommand{0x1403730D0, 0x1404C2520};
	WEAK symbol<void(const dvar_t* dvar, unsigned int integer)> Dvar_SetInt{0, 0x1404C2F40};
	WEAK symbol<void(const dvar_t* dvar, const char* string)> Dvar_SetString{0x140373DE0, 0x1404C3610};
	WEAK symbol<void(const dvar_t* dvar, bool value)> Dvar_SetBool{0x0, 0x1404C1F30};
	WEAK symbol<void(const char*, const char*, DvarSetSource)> Dvar_SetFromStringByNameFromSource{0x1403737D0, 0x1404C2E40};
	WEAK symbol<const char*(dvar_t* dvar, DvarValue value)> Dvar_ValueToString{0x140374E10, 0x1404C47B0};

	WEAK symbol<dvar_t*(const char* dvarName, bool value, unsigned int flags)> Dvar_RegisterBool{0x140371850, 0x1404C0BE0};
	WEAK symbol<dvar_t*(const char* dvarName, const char** valueList, int defaultIndex, unsigned int flags)> Dvar_RegisterEnum{0x140371B30, 0x1404C0EC0};
	WEAK symbol<dvar_t*(const char* dvarName, float value, float min, float max, unsigned int flags)> Dvar_RegisterFloat{0x140371C20, 0x1404C0FB0};
	WEAK symbol<dvar_t*(const char* dvarName, int value, int min, int max, unsigned int flags)> Dvar_RegisterInt{0x140371CF0, 0x1404C1080};
	WEAK symbol<dvar_t*(const char* dvarName, const char* value, unsigned int flags)> Dvar_RegisterString{0x140372050, 0x1404C1450};
	WEAK symbol<dvar_t*(const char* dvarName, float x, float y, float min, float max, unsigned int flags)> Dvar_RegisterVec2{0x140372120, 0x1404C1520};
	WEAK symbol<dvar_t*(const char* dvarName, float x, float y, float z, float min, float max, unsigned int flags)> Dvar_RegisterVec3{0x140372230, 0x1404C1600};
	WEAK symbol<dvar_t*(const char* dvarName, float x, float y, float z, float w, float min, float max, unsigned int flags)> Dvar_RegisterVec4{0x140372430, 0x1404C1800};

	WEAK symbol<DWOnlineStatus()> dwGetLogOnStatus{0, 0x14053CCB0};
	// Made up names
	WEAK symbol<bool()> dwIsNetOnline{0, 0x1404D3CD0};
	WEAK symbol<const XNADDR*()> dwGetLocalCommonAddr{0, 0x1404D5800};
	WEAK symbol<void*(void* result, const netadr_s* address)> dwGetConnection{0, 0x140509B10};
	WEAK symbol<const XNKID*(int addrHandleIndex)> dwGetConnectionSecurityID{0, 0x14050A300};
	WEAK symbol<void(XNKID* id, XNKEY* key)> dwCreateSessionKey{0, 0x140509030};
	WEAK symbol<bool(const XNKID* id, const XNKEY* key)> dwRegisterSessionKey{0, 0x14050A0F0};

	WEAK symbol<long long(const char* qpath, char** buffer)> FS_ReadFile{0x140362390, 0x1404AF380};
	WEAK symbol<void(void* buffer)> FS_FreeFile{0x140362380, 0x1404AF370};
	WEAK symbol<void (const char *gameName)> FS_Startup{0x140361940, 0x1404AE930};
	WEAK symbol<void (const char *path, const char *dir, int bLanguageDirectory, int iLanguage)> FS_AddGameDirectory{0x14035F3F0, 0x1404ACF80};
	WEAK symbol<void (const char *path, const char *dir)> FS_AddLocalizedGameDirectory{0x14035F5C0, 0x1404AD170};

	WEAK symbol<void()> GScr_LoadConsts{0x140283970, 0x1403479C0};
	WEAK symbol<unsigned int(unsigned int parentId, unsigned int name)> FindVariable{0x1403166D0, 0x1403F2DC0};
	WEAK symbol<unsigned int(int entnum, unsigned int classnum)> FindEntityId{0x1403166D0, 0x1403F2CC0};
	WEAK symbol<scr_string_t(unsigned int parentId, unsigned int id)> GetVariableName{0x1403170E0, 0x1403F37F0};
	WEAK symbol<void(VariableValue* result, unsigned int classnum, int entnum, int offset)> GetEntityFieldValue{0x14031AAD0, 0x1403F72A0};
	WEAK symbol<unsigned int(unsigned int)> GetObjectType{0x140316F70, 0x1403F3670};
	WEAK symbol<unsigned int(unsigned int, unsigned int)> GetVariable{0x0, 0x1403F3730};

	WEAK symbol<void()> G_Glass_Update{0x14021D540, 0x1402EDEE0};
	WEAK symbol<int(int clientNum)> G_GetClientScore{0, 0x1402F6AB0};
	WEAK symbol<unsigned int(const char* name)> G_GetWeaponForName{0x140274590, 0x14033FF60};
	WEAK symbol<int(playerState_s* ps, unsigned int weapon, int dualWield, int startInAltMode, int, int, int, char)> G_GivePlayerWeapon{0x1402749B0, 0x140340470};
	WEAK symbol<void(playerState_s* ps, unsigned int weapon, int hadWeapon)> G_InitializeAmmo{0x1402217F0, 0x1402F22B0};
	WEAK symbol<void(int clientNum, unsigned int weapon)> G_SelectWeapon{0x140275380, 0x140340D50};
	WEAK symbol<int(playerState_s* ps, unsigned int weapon)> G_TakePlayerWeapon{0x1402754E0, 0x1403411D0};
	WEAK symbol<void()> G_SetupLevelWeaponDef{0x0, 0x140340DE0};

	WEAK symbol<char*(char* string)> I_CleanStr{0x140379010, 0x1404C99A0};

	WEAK symbol<char*(GfxImage *image, uint32_t width, uint32_t height, uint32_t depth, uint32_t mipCount, uint32_t imageFlags, DXGI_FORMAT imageFormat, const char *name, const D3D11_SUBRESOURCE_DATA *initData)> Image_Setup{0x1404858D0, 0x1405A3150};

	WEAK symbol<const char*(int, int, int)> Key_KeynumToString{0x14013F380, 0x140207C50};

	WEAK symbol<unsigned int(int)> Live_SyncOnlineDataFlags{0x1404459A0, 0x140562830};
	WEAK symbol<void(int localControllerIndex)> LiveStorage_StatsWriteNotNeeded{0x1402F51F0, 0x1403C3CD0};

	WEAK symbol<void(int localClientNum, const char* menuName, int isPopup, int isModal, unsigned int isExclusive)> LUI_OpenMenu{0, 0x14048E450};
	WEAK symbol<void()> LUI_EnterCriticalSection{0, 0x1400D2B10};
	WEAK symbol<void()> LUI_LeaveCriticalSection{0, 0x1400D7620};

	WEAK symbol<PartyData*()> Lobby_GetPartyData{0, 0x14021BC00};

	WEAK symbol<bool(int localClientNum, const char* menuName)> Menu_IsMenuOpenAndVisible{0, 0x140488570};

	WEAK symbol<Material*(const char* material)> Material_RegisterHandle{0x1404919D0, 0x1405AFBE0};

	WEAK symbol<void(msg_t* msg, char* data, int length)> MSG_Init{0, 0x1403D4430};
	WEAK symbol<void(msg_t* msg, int value, int bits)> MSG_WriteBits{0, 0x1403D51C0};
	WEAK symbol<void(msg_t* msg, bool value)> MSG_WriteBit{0, 0x1403D5330};
	WEAK symbol<void(msg_t* msg, int value)> MSG_WriteByte{0, 0x1403D53C0};
	WEAK symbol<void(msg_t* msg, const void* data, int length)> MSG_WriteData{0, 0x1403D53E0};
	WEAK symbol<void(msg_t* msg, const char* string)> MSG_WriteString{0, 0x1403D54E0};

	WEAK symbol<void(netadr_s*, sockaddr*)> NetadrToSockadr{0, 0x1404B6F10};
	WEAK symbol<void(const sockaddr*, netadr_s*)> SockadrToNetadr{0, 0x1404B6F60};

	WEAK symbol<void(netsrc_t, netadr_s*, const char*)> NET_OutOfBandPrint{0, 0x1403DADC0};
	WEAK symbol<void(netsrc_t sock, int length, const void* data, const netadr_s* to)> NET_SendLoopPacket{0, 0x1403DAF80};
	WEAK symbol<long long(const netadr_s* address, msg_t* msg, int socket)> NET_SendReliable{0, 0x1404CB2D0};
	WEAK symbol<bool(const char* s, netadr_s* a)> NET_StringToAdr{0, 0x1403DB070};

	WEAK symbol<void(int controllerIndex, const XSESSION_INFO* sessionInfo, int fromInvite)> PartyAtomic_AcceptInviteMP{0, 0x140234110};
	// Made up names
	WEAK symbol<void(PartyAtomicJoinInfo* joinInfo, PartyData* party)> PartyAtomic_CancelForParty{0, 0x1402340A0};
	WEAK symbol<char(PartyData* party, void* activeClient, const char* reason, int, int)> PartyClient_EndParty{0, 0x14021DA60};
	WEAK symbol<void(PartyData* party, int notify)> Party_StopPartyInternal{0, 0x1402277E0};
	WEAK symbol<int(const PartyData* party, const netadr_s* address)> PartyClient_IsFromHost{0, 0x140221480};
	WEAK symbol<void(PartyData* party, PartyHostDetails* host)> PartyClient_HeardFromHost{0, 0x14021E810};
	WEAK symbol<int(int controllerIndex, unsigned long long ownXuid, unsigned int partyMember, msg_t* followMessage)> PartyHost_ReserveLobbySlot{0, 0x14022B190};
	WEAK symbol<void(const PartyData* party, const netadr_s* address, unsigned int reason)> PartyHost_RefuseJoin{0, 0x14022AE50};
	WEAK symbol<void(PartyData* party, unsigned char member, int notify, const char* reason)> Party_RemoveMember{0, 0x14022F220};
	WEAK symbol<void(PartyData* party)> Party_StopParty{0, 0x1402277D0};
	WEAK symbol<bool(const SessionData* session)> Session_IsWithoutMatchmaking{0, 0x140533090};

	WEAK symbol<void(float x, float y, float width, float height, float s0, float t0, float s1, float t1,
	                 float* color, Material* material)> R_AddCmdDrawStretchPic{0x1404A2580, 0x1405C0CB0};
	WEAK symbol<void(const char*, int, Font_s*, float, float, float, float, float, float*, int)> R_AddCmdDrawText{0x1404A2BF0, 0x1405C1320};

	WEAK symbol<void(const char*, int, Font_s*, float, float, float, float, float, const float*, int, int, char)> R_AddCmdDrawTextWithCursor{0x1404A35E0, 0x1405C1D10};
	WEAK symbol<Font_s*(const char* font)> R_RegisterFont{0x140481F90, 0x14059F3C0};
	WEAK symbol<void()> R_SyncRenderThread{0x1404A4D60, 0x1405C34F0};
	WEAK symbol<int(const char* text, int maxChars, Font_s* font)> R_TextWidth{0x140482270, 0x14059F6B0};

	WEAK symbol<ScreenPlacement*()> ScrPlace_GetViewPlacement{0x14014FA70, 0x14023CB50};

	WEAK symbol<unsigned int()> Scr_AllocArray{0x140317C50, 0x1403F4280};
	WEAK symbol<const float*(const float* v)> Scr_AllocVector{0x140317D10, 0x1403F4370};
	WEAK symbol<const char*(unsigned int index)> Scr_GetString{0x14031C570, 0x1403F8C50};
	WEAK symbol<void(const char* value)> Scr_AddString{0x0, 0x1403F7C10};
	WEAK symbol<void(int value)> Scr_AddInt{0x0, 0x1403F7B30};
	WEAK symbol<int(unsigned int index)> Scr_GetInt{0x14031C1F0, 0x1403F88D0};
	WEAK symbol<float(unsigned int index)> Scr_GetFloat{0x14031C090, 0x1403F8820};
	WEAK symbol<void(unsigned int index, float* vectorValue)> Scr_GetVector{0x14031C7E0, 0x1403F8EC0};
	WEAK symbol<unsigned int()> Scr_GetNumParam{0x14031C2A0, 0x1403F8980};
	WEAK symbol<void()> Scr_ClearOutParams{0x14031B7C0, 0x1403F8040};
	WEAK symbol<scr_entref_t(unsigned int entId)> Scr_GetEntityIdRef{0x14031A0D0, 0x1403F68A0};
	WEAK symbol<int(unsigned int classnum, int entnum, int offset)> Scr_SetObjectField{0x14026B620, 0x140339450};
	WEAK symbol<void(void* ent, unsigned int stringValue, unsigned int paramcount)> Scr_Notify{0x0, 0x140339120};
	WEAK symbol<void(unsigned int id, unsigned int stringValue, unsigned int paramcount)> Scr_NotifyId{0x14031CB80, 0x1403F92D0};
	WEAK symbol<bool(VariableValue* value)> Scr_CastString{0x140317EA0, 0x1403F4500};

	WEAK symbol<unsigned __int16(int handle, unsigned int paramcount)> Scr_ExecThread{0x14031B8C0, 0x1403F8120};
	WEAK symbol<unsigned int(const char* name)> Scr_LoadScript{0x140311CD0, 0x1403EE250};
	WEAK symbol<unsigned int(const char* filename, unsigned int name)> Scr_GetFunctionHandle{0x140311B50, 0x1403EE0D0};
	WEAK symbol<unsigned int(void* func, int type, unsigned int name)> Scr_RegisterFunction{0x1403115B0, 0x1403EDAE0};
	WEAK symbol<unsigned int(const char** pName, int* type)> Scr_GetFunction{0x140263E90, 0x1403318B0};

	WEAK symbol<unsigned int(unsigned int localId, const char* pos, unsigned int paramcount)> VM_Execute{0x0, 0x1403F9E40};
	WEAK symbol<void()> Scr_ErrorInternal{0x14031B840, 0x1403F80A0};

	WEAK symbol<const char*(scr_string_t stringValue)> SL_ConvertToString{0x140314850, 0x1403F0F10};
	WEAK symbol<scr_string_t(const char* str)> SL_FindString{0x140314AF0, 0x1403F11C0};
	WEAK symbol<scr_string_t(const char* str, unsigned int user)> SL_GetString{0x140314D90, 0x1403F1440};
	WEAK symbol<unsigned int(char const* str)> SL_GetCanonicalString{0x140311770, 0x1403EDCA0};

	WEAK symbol<void(int arg, char* buffer, int bufferLength)> SV_Cmd_ArgvBuffer{0x1402EEFD0, 0x1403B05C0};
	WEAK symbol<void(const char* text_in)> SV_Cmd_TokenizeString{0, 0x1403B0640};
	WEAK symbol<void()> SV_Cmd_EndTokenizedString{0, 0x1403B0600};

	WEAK symbol<mp::gentity_s*(const char* name)> SV_AddBot{0, 0x140438EC0};
	WEAK symbol<bool(int clientNum)> SV_BotIsBot{0, 0x140427300};
	WEAK symbol<const char*()> SV_BotGetRandomName{0, 0x1404267E0};
	WEAK symbol<mp::gentity_s*(int)> SV_AddTestClient{0, 0x140439190};
	WEAK symbol<bool(mp::gentity_s*)> SV_CanSpawnTestClient{0, 0x140439460};
	WEAK symbol<int(mp::gentity_s* ent)> SV_SpawnTestClient{0, 0x14043C750};

	WEAK symbol<void(mp::gentity_s*)> SV_AddEntity{0, 0x1403388B0};

	WEAK symbol<void(netadr_s* from)> SV_DirectConnect{0, 0x1404397A0};
	WEAK symbol<char(void* session, netadr_s* from)> SV_FindReconnectSlotByAddress{0, 0x140222B20};
	WEAK symbol<void(mp::client_t* client)> SV_DropClient{0, 0x140438A30};
	WEAK symbol<void(mp::client_t*, const char*, int)> SV_ExecuteClientCommand{0, 0x15121D8E6};
	WEAK symbol<void(int localClientNum)> SV_FastRestart{0, 0x1404374E0};
	WEAK symbol<int(mp::client_t* client, const unsigned char* cmd, int cmdSize)> SV_CanReplaceServerCommand{0x0, 0x140441A00};
	WEAK symbol<const char*(int clientNum)> SV_GetGuid{0, 0x14043E1E0};
	WEAK symbol<int(int clientNum)> SV_GetClientPing{0, 0x14043E1C0};
	WEAK symbol<playerState_s*(int num)> SV_GetPlayerstateForClientNum{0x1403F3AB0, 0x14043E260};
	WEAK symbol<void(int clientNum, const char* reason)> SV_KickClientNum{0, 0x1404377A0};
	WEAK symbol<bool()> SV_Loaded{0x1403F42C0, 0x14043FA50};
	WEAK symbol<bool(const char* map)> SV_MapExists{0, 0x140437800};
	WEAK symbol<void(int localClientNum, const char* map, bool mapIsPreloaded)> SV_StartMap{0, 0x140438320};
	WEAK symbol<void(int localClientNum, const char* map, bool mapIsPreloaded, bool migrate)> SV_StartMapForParty{0, 0x140438490};

	WEAK symbol<void(int index, const char* string)> SV_SetConfigstring{0, 0x14043FCA0};

	WEAK symbol<void(char* path, int pathSize, Sys_Folder folder, const char* filename, const char* ext)> Sys_BuildAbsPath{0x14037BBE0, 0x1404CC7E0};
	WEAK symbol<HANDLE(int folder, const char* baseFileName)> Sys_CreateFile{0x14037BCA0, 0x1404CC8A0};
	WEAK symbol<void(const char* error, ...)> Sys_Error{0x14038C770, 0x1404D6260};
	WEAK symbol<bool(const char* path)> Sys_FileExists{0x14038C810, 0x1404D6310};
	WEAK symbol<bool()> Sys_IsDatabaseReady2{0x1402FF980, 0x1403E1840};
	WEAK symbol<int()> Sys_Milliseconds{0x14038E9F0, 0x1404D8730};
	WEAK symbol<bool(int, void const*, const netadr_s*)> Sys_SendPacket{0x14038E720, 0x1404D8460};
	WEAK symbol<void(Sys_Folder, const char* path)> Sys_SetFolder{0x14037BDD0, 0x1404CCA10};
	WEAK symbol<void()> Sys_ShowConsole{0x14038FA90, 0x1404D98B0};
	WEAK symbol<bool()> Sys_IsMainThread{0x1402FF9C0, 0x1403E1880};

	WEAK symbol<const char*(const char*)> UI_GetMapDisplayName{0, 0x1403B1CD0};
	WEAK symbol<const char*(const char*)> UI_GetGameTypeDisplayName{0, 0x1403B1670};
	WEAK symbol<void(unsigned int localClientNum, const char** args)> UI_RunMenuScript{0, 0x140490060};
	WEAK symbol<int(const char* text, int maxChars, Font_s* font, float scale)> UI_TextWidth{0, 0x140492380};

	WEAK symbol<const char*()> SEH_GetCurrentLanguageName{0x140339300, 0x1404745C0};
	WEAK symbol<bool(const char* name, int* langIndex)> SEH_GetLanguageIndexForName{0x140339330, 0x1404745F0};
	WEAK symbol<const char*(int langIndex)> SEH_GetLanguageName{0x1403393B0, 0x140474670};

	WEAK symbol<void*(unsigned int size, unsigned int alignment, unsigned int type, int source)> PMem_AllocFromSource_NoDebug{0x1403775F0, 0x1404C7BA0};
	WEAK symbol<void*(unsigned int size)> Hunk_AllocateTempMemoryHighInternal{0x140369D60, 0x1404B68B0};

	WEAK symbol<void(unsigned __int64 markPos)> LargeLocalResetToMark{0x140369C40, 0x1404B6790};

	WEAK symbol<void(char* dest, const char* src, int destsize)> I_strncpyz{0x1403793B0, 0x1404C9E60};
	WEAK symbol<void(char* dest, int size, const char* src)> I_strncat{0x1403792E0, 0x1404C9D90};

	WEAK symbol<void(const char* pszCommand, char* pszBuffer, int iBufferSize)> MSG_WriteReliableCommandToBuffer{0x0, 0x1403E1090};

	WEAK symbol<int(const char* s0, const char* s1, int n)> I_strnicmp{0x1403793E0, 0x1404C9E90};

	WEAK symbol<void*(jmp_buf* Buf, int Value)> longjmp{0x14059C5C0, 0x1406FD930};
	WEAK symbol<int(jmp_buf* Buf)> _setjmp{0x14059CD00, 0x1406FE070};

	/***************************************************************
	 * Variables
	 **************************************************************/

	WEAK symbol<int> keyCatchers{0x1413D5B00, 0x1417E168C};
	WEAK symbol<PlayerKeyState> playerKeys{0x1413BC5DC, 0x1417DA46C};

	WEAK symbol<CmdArgs> cmd_args{0x1492EC6F0, 0x1479ECB00};
	WEAK symbol<CmdArgs> sv_cmd_args{0x1492EC7A0, 0x1479ECBB0};
	WEAK symbol<cmd_function_s*> cmd_functions{0x1492EC848, 0x1479ECC58};

	WEAK symbol<int> dvarCount{0x14A7BFF34, 0x14B32AA30};
	WEAK symbol<dvar_t*> sortedDvars{0x14A7BFF50, 0x14B32AA50};

	WEAK symbol<unsigned int> levelEntityId{0x149AF55B0, 0x14815DEB0};
	WEAK symbol<int> g_script_error_level{0x14A1917A8, 0x1487F9FA4};
	WEAK symbol<jmp_buf> g_script_error{0x14A1917B0, 0x1487FA0C0};
	WEAK symbol<scr_classStruct_t> g_classMap{0x14080A840, 0x1409BE1B0};

	WEAK symbol<float> com_codeTimeScale{0x0, 0x147B754EC};

	WEAK symbol<scrVarGlob_t> scr_VarGlob{0x149B1D680, 0x148185F80};
	WEAK symbol<scrVmPub_t> scr_VmPub{0x14A1938C0, 0x1487FC1C0};
	WEAK symbol<function_stack_t> scr_function_stack{0x14A19DE40, 0x148806740};

	WEAK symbol<const char*> command_whitelist{0x140808EF0, 0x1409B8DC0};

	WEAK symbol<SOCKET> query_socket{0, 0x14B5B9180};

	WEAK symbol<Playlist> playlists{0, 0x147ADC110};
	WEAK symbol<PartyData> g_partyData{0, 0x141DE29F0};
	WEAK symbol<PartyAtomicJoinInfo> g_partyAtomicJoinInfo{0, 0x141DDD870};

	WEAK symbol<int> level_time{0x0, 0x144959C2C};

	WEAK symbol<int> com_frameTime{0x0, 0x147B74C58};

	WEAK symbol<void*> DB_XAssetPool{0x140804690, 0x1409B40D0};
	WEAK symbol<unsigned int> db_hashTable{0x142C3E050, 0x143716B10};
	WEAK symbol<XAssetEntry> g_assetEntryPool{0x142CC2400, 0x14379F100};
	WEAK symbol<int> g_poolSize{0x140804140, 0x1409B4B90};
	WEAK symbol<const char*> g_assetNames{0x140803C90, 0x1409B3180};
	WEAK symbol<int> g_compressor{0x141598580, 0x141E0B080};

	WEAK symbol<DWORD> threadIds{0x149632EC0, 0x147DCEA30};

	WEAK symbol<GfxDrawMethod_s> gfxDrawMethod{0x14CDFAFE8, 0x14D80FD98};

	WEAK symbol<unsigned int> tls_index{0x14F65DAF0, 0x150085C44};

	namespace mp
	{
		WEAK symbol<gentity_s> g_entities{0, 0x144758C70};
		WEAK symbol<game_hudelem_s> g_hudelems{0, 0x144729C40}; // [1024]
		WEAK symbol<agent_s*> g_agents{0, 0x144959790}; // [24]
		WEAK symbol<client_t> svs_clients{0, 0x1496C4B10};
		WEAK symbol<int> svs_numclients{0, 0x1496C4B0C};

		WEAK symbol<int> gameTime{0, 0x144959C2C};
		WEAK symbol<int> serverTime{0, 0x1496C4B00};

		WEAK symbol<int> ping{0, 0x1417E6A84};

		WEAK symbol<int> sv_serverId_value{0, 0x1488A9A60};
		WEAK symbol<scr_string_t> sv_emptyConfigString{0, 0x14AC78F20};
		WEAK symbol<scr_string_t> sv_configstrings{0, 0x14AC78F24}; // [5219]

		WEAK symbol<char> virtualLobby_loaded{0, 0x1417E161D};
		WEAK symbol<SupplyPackage> supplyPackages{0, 0x1412E2950}; // [12]
		WEAK symbol<connstate_t> connectionState{0, 0x1417E1690};
	}

	namespace sp
	{
		WEAK symbol<gentity_s> g_entities{0x143C26DC0, 0};
	}

	namespace hks
	{
		WEAK symbol<lua_State*> lua_state{0, 0x1412E2B50};
		WEAK symbol<void(lua_State* s, const char* str, unsigned int l)> hksi_lua_pushlstring{0x140010AC0, 0x1400290B0};
		WEAK symbol<HksObject*(HksObject* result, lua_State* s, const HksObject* table, const HksObject* key)> hks_obj_getfield{0, 0x14009D3C0};
		WEAK symbol<void(lua_State* s, const HksObject* tbl, const HksObject* key, const HksObject* val)> hks_obj_settable{0, 0x14009E480};
		WEAK symbol<HksObject* (HksObject* result, lua_State* s, const HksObject* table, const HksObject* key)> hks_obj_gettable{0, 0x14009D800};
		WEAK symbol<void(lua_State* s, int nargs, int nresults, const unsigned int* pc)> vm_call_internal{0, 0x1400C9EC0};
		WEAK symbol<HashTable*(lua_State* s, unsigned int arraySize, unsigned int hashSize)> Hashtable_Create{0, 0x14008AAE0};
		WEAK symbol<cclosure*(lua_State* s, lua_function function, int num_upvalues, int internal_, int profilerTreatClosureAsFunc)> cclosure_Create{0, 0x14008AD00};
		WEAK symbol<int(lua_State* s, int t)> hksi_luaL_ref{0, 0x1400A7D60};
		WEAK symbol<void(lua_State* s, int t, int ref)> hksi_luaL_unref{0, 0x1400A0660};
		WEAK symbol<int(lua_State* s, const HksCompilerSettings* options, const char* buff, unsigned __int64 sz, const char* name)> hksi_hksL_loadbuffer{0, 0x14009ECA0};
		WEAK symbol<int(lua_State* s, const char* what, lua_Debug* ar)> hksi_lua_getinfo{0, 0x1400A0C00};
		WEAK symbol<int(lua_State* s, int level, lua_Debug* ar)> hksi_lua_getstack{0, 0x1400A0EC0};
		WEAK symbol<void(lua_State* s, const char* fmt, ...)> hksi_luaL_error{0, 0x1400A03D0};
		WEAK symbol<const char*> s_compilerTypeName{0, 0x1409AB270};
	}
}
