#pragma once
#include <stdint.h>
// Generated from the repository's AMD DCN 4.1 register headers; source hashes
// and exact register names are recorded in reference-registers.json.
namespace n48topology {
struct Reg {uint32_t segment,offset,mask;};
constexpr Reg Otg[]={
    {2u,0x1b43u,0xffffffffu}, // OTG0_OTG_CONTROL
    {2u,0x1bc3u,0xffffffffu}, // OTG1_OTG_CONTROL
    {2u,0x1c43u,0xffffffffu}, // OTG2_OTG_CONTROL
    {2u,0x1cc3u,0xffffffffu}, // OTG3_OTG_CONTROL
};
constexpr Reg Odm[]={
    {2u,0x1acbu,0xffff0303u}, // ODM0_OPTC_DATA_SOURCE_SELECT
    {2u,0x1adbu,0xffff0303u}, // ODM1_OPTC_DATA_SOURCE_SELECT
    {2u,0x1aebu,0xffff0303u}, // ODM2_OPTC_DATA_SOURCE_SELECT
    {2u,0x1afbu,0xffff0303u}, // ODM3_OPTC_DATA_SOURCE_SELECT
};
constexpr Reg Hpd[]={
    {2u,0x175au,0xffffffffu}, // HPD0_DC_HPD_INT_STATUS
    {2u,0x1762u,0xffffffffu}, // HPD1_DC_HPD_INT_STATUS
    {2u,0x176au,0xffffffffu}, // HPD2_DC_HPD_INT_STATUS
    {2u,0x1772u,0xffffffffu}, // HPD3_DC_HPD_INT_STATUS
};
constexpr Reg Hpo[]={
    {2u,0x365du,0x1u}, // DP_SYM32_ENC0_DP_SYM32_ENC_CONTROL
    {2u,0x3731u,0x1u}, // DP_SYM32_ENC1_DP_SYM32_ENC_CONTROL
    {2u,0x3805u,0x1u}, // DP_SYM32_ENC2_DP_SYM32_ENC_CONTROL
    {2u,0x38d9u,0x1u}, // DP_SYM32_ENC3_DP_SYM32_ENC_CONTROL
};
constexpr Reg Frl[]={
    {3u,0x95bu,0x1u}, // HDMI_LINK_ENC_CONTROL
    {3u,0x8dfu,0x1u}, // HDMI_TB_ENC_CONTROL
};
constexpr Reg FeOn[]={
    {2u,0x2095u,0x1u}, // DIG0_DIG_FE_EN_CNTL
    {2u,0x21b9u,0x1u}, // DIG1_DIG_FE_EN_CNTL
    {2u,0x22ddu,0x1u}, // DIG2_DIG_FE_EN_CNTL
    {2u,0x2401u,0x1u}, // DIG3_DIG_FE_EN_CNTL
};
constexpr Reg BeOn[]={
    {2u,0x20bdu,0x1u}, // DIG0_DIG_BE_EN_CNTL
    {2u,0x21e1u,0x1u}, // DIG1_DIG_BE_EN_CNTL
    {2u,0x2305u,0x1u}, // DIG2_DIG_BE_EN_CNTL
    {2u,0x2429u,0x1u}, // DIG3_DIG_BE_EN_CNTL
};
constexpr Reg Fe[]={
    {2u,0x2093u,0xffffffffu}, // DIG0_DIG_FE_CNTL
    {2u,0x21b7u,0xffffffffu}, // DIG1_DIG_FE_CNTL
    {2u,0x22dbu,0xffffffffu}, // DIG2_DIG_FE_CNTL
    {2u,0x23ffu,0xffffffffu}, // DIG3_DIG_FE_CNTL
};
constexpr Reg Be[]={
    {2u,0x20bcu,0xffffffffu}, // DIG0_DIG_BE_CNTL
    {2u,0x21e0u,0xffffffffu}, // DIG1_DIG_BE_CNTL
    {2u,0x2304u,0xffffffffu}, // DIG2_DIG_BE_CNTL
    {2u,0x2428u,0xffffffffu}, // DIG3_DIG_BE_CNTL
};
constexpr Reg Mux[]={
    {3u,0x2f2u,0xfu}, // MPC_OUT0_MUX
    {3u,0x2f6u,0xfu}, // MPC_OUT1_MUX
    {3u,0x2fau,0xfu}, // MPC_OUT2_MUX
    {3u,0x2feu,0xfu}, // MPC_OUT3_MUX
};
constexpr Reg Top[]={
    {3u,0x0u,0xfu}, // MPCC0_MPCC_TOP_SEL
    {3u,0x15u,0xfu}, // MPCC1_MPCC_TOP_SEL
    {3u,0x2au,0xfu}, // MPCC2_MPCC_TOP_SEL
    {3u,0x3fu,0xfu}, // MPCC3_MPCC_TOP_SEL
};
constexpr Reg Bot[]={
    {3u,0x1u,0xfu}, // MPCC0_MPCC_BOT_SEL
    {3u,0x16u,0xfu}, // MPCC1_MPCC_BOT_SEL
    {3u,0x2bu,0xfu}, // MPCC2_MPCC_BOT_SEL
    {3u,0x40u,0xfu}, // MPCC3_MPCC_BOT_SEL
};
constexpr Reg Opp[]={
    {3u,0x2u,0xfu}, // MPCC0_MPCC_OPP_ID
    {3u,0x17u,0xfu}, // MPCC1_MPCC_OPP_ID
    {3u,0x2cu,0xfu}, // MPCC2_MPCC_OPP_ID
    {3u,0x41u,0xfu}, // MPCC3_MPCC_OPP_ID
};
}
