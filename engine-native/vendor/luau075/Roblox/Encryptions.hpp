// Encrypted field wrappers for the 0.751 client Luau (version-dd5930ab197f4590).
// Values taken from information/version-dd5930ab197f4590/reference/encs.hpp.
// Calibration: vmvalN in the reference dump == VMValueN here (verified against
// the 0.750 layout where both lists overlap).
#pragma once

#include <Roblox/EncryptionsHelper.hpp>

#define PROTO_LINEINFO_ENC      VMValue2
#define PROTO_LOCVARS_ENC       VMValue1
#define PROTO_UPVALUES_ENC      VMValue1
#define PROTO_DEBUGINSN_ENC     VMValue4
#define PROTO_TYPEINFO_ENC      VMValue4
#define PROTO_SOURCE_ENC        VMValue3
#define PROTO_ABSLINEINFO_ENC   VMValue2
#define PROTO_DEBUGNAME_ENC     VMValue4
#define PROTO_USERDATA_ENC      VMValue2
#define UDATA_META_ENC          VMValue1
#define CLOSURE_DEBUGNAME_ENC   VMValue0
#define CLOSURE_CONT_ENC        VMValue2
#define TSTRING_HASH_ENC        VMValue1
#define LSTATE_STACKSIZE_ENC    VMValue3
#define PROTO_P_ENC             VMValue0
