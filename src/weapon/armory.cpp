#include "weapon/armory.hpp"

#include <cctype>

namespace bfvr::weapon::armory
{
	namespace
	{
		struct gun_kit
		{
			std::string_view gun;
			std::string_view ids; // every attachment unlock it has, separated by spaces
		};
		// pipe `unlockfind <gun>_` over the 51 crate guns in Shanghai (2026-11-25, re/notes/weapon.md "The Armory's
		// attachments"); U_Pecheneg_PBS-4 (a suppressor, barrel slot) left out. Grips and bipods added 2026-12-13 (`unlockfind
		// <prefix>Foregrip` / `Bipod` once the search took in UnlockAsset), with the USAS-12's Prisma; the SPAS-12 has none.
		constexpr gun_kit kits[] = {
			{ "U_MP412Rex", "U_MP412REX_FlashLight U_MP412REX_GreenLaser U_MP412REX_PistolCombo U_MP412REX_TargetPointer U_MP412REX_TriBeam" },
			{ "U_CBJ-MS", "U_CBJ-MS_ATN_Thor U_CBJ-MS_CantedIronSights U_CBJ-MS_Flashlight U_CBJ-MS_GreenLaser U_CBJ-MS_PEQ15 U_CBJ-MS_TargetPointer U_CBJ-MS_TriBeam" },
			{ "U_Scorpion", "U_Scorpion_ATN_Thor U_Scorpion_CantedIronSights U_Scorpion_Flashlight U_Scorpion_GreenLaser U_Scorpion_PEQ15 U_Scorpion_TargetPointer U_Scorpion_TriBeam U_Scorpion_Foregrip_Angled U_Scorpion_Foregrip_Ergo U_Scorpion_Foregrip_Folding U_Scorpion_Foregrip_Potato U_Scorpion_Foregrip_Stubby U_Scorpion_Foregrip_Vertical" },
			{ "U_JS2", "U_JS2_ATN_Thor U_JS2_CantedIronSights U_JS2_FlashLight U_JS2_GreenLaser U_JS2_PEQ15 U_JS2_TargetPointer U_JS2_TriBeam" },
			{ "U_MX4", "U_MX4_ATN_Thor U_MX4_CantedIronSights U_MX4_Flashlight U_MX4_GreenLaser U_MX4_PEQ15 U_MX4_TargetPointer U_MX4_TriBeam U_MX4_Foregrip_Angled U_MX4_Foregrip_Ergo U_MX4_Foregrip_Folding U_MX4_Foregrip_Potato U_MX4_Foregrip_Stubby U_MX4_Foregrip_Vertical" },
			{ "U_P90", "U_P90_ATN_Thor U_P90_CantedIronSights U_P90_Flashlight U_P90_GreenLaser U_P90_PEQ15 U_P90_Targetpointer U_P90_TriBeam" },
			{ "U_MagpulPDR", "U_MagpulPDR_CantedIronSights U_MagpulPDR_Flashlight U_MagpulPDR_GreenLaser U_MagpulPDR_PEQ15 U_MagpulPDR_Targetpointer U_MagpulPDR_TriBeam" },
			{ "U_PP2000", "U_PP2000_CantedIronSights U_PP2000_Flashlight U_PP2000_GreenLaser U_PP2000_PEQ15 U_PP2000_Targetpointer U_PP2000_TriBeam" },
			{ "U_UMP45", "U_UMP45_ATN_Thor U_UMP45_CantedIronSights U_UMP45_Flashlight U_UMP45_GreenLaser U_UMP45_PEQ15 U_UMP45_Targetpointer U_UMP45_TriBeam U_UMP45_Foregrip_Angled U_UMP45_Foregrip_Ergo U_UMP45_Foregrip_Folding U_UMP45_Foregrip_Potato U_UMP45_Foregrip_Stubby U_UMP45_Foregrip_Vertical" },
			{ "U_870", "U_870_ACOG U_870_ATN_Thor U_870_CantedIronSights U_870_Compact4X U_870_CP1_Prismatic U_870_Flashlight U_870_GreenLaser U_870_IRNV U_870_M145 U_870_Magnifier U_870_PEQ15 U_870_PKA U_870_PSO-1 U_870_Target_Pointer U_870_TriBeam" },
			{ "U_HAWK", "U_HAWK_ACOG U_HAWK_ATN_Thor U_HAWK_CantedIronSights U_HAWK_Compact4X U_HAWK_CP1_Prismatic U_HAWK_Flashlight U_HAWK_GreenLaser U_HAWK_IRNV U_HAWK_M145 U_HAWK_Magnifier U_HAWK_PEQ15 U_HAWK_PKA U_HAWK_PSO-1 U_HAWK_Target_Pointer U_HAWK_TriBeam" },
			{ "U_M1014", "U_M1014_Acog U_M1014_ATN_Thor U_M1014_CantedIronSights U_M1014_Compact4X U_M1014_CP1_Prismatic U_M1014_Flashlight U_M1014_GreenLaser U_M1014_IRNV U_M1014_M145 U_M1014_Magnifier U_M1014_PEQ15 U_M1014_PKA U_M1014_PSO-1 U_M1014_Targetpointer U_M1014_TriBeam U_M1014_Foregrip_Angled U_M1014_Foregrip_Ergo U_M1014_Foregrip_Folding U_M1014_Foregrip_Potato U_M1014_Foregrip_Stubby U_M1014_Foregrip_Vertical" },
			{ "U_QBS09_SP", "U_QBS09_Acog U_QBS09_ATN_Thor U_QBS09_CantedIronSights U_QBS09_Compact4x U_QBS09_CP1_Prismatic U_QBS09_Flashlight U_QBS09_GreenLaser U_QBS09_IRNV U_QBS09_M145 U_QBS09_Magnifier U_QBS09_PEQ_15 U_QBS09_PKA U_QBS09_PSO-1 U_QBS09_Targetpointer U_QBS09_TriBeam U_QBS09_Foregrip_Angled U_QBS09_Foregrip_Ergo U_QBS09_Foregrip_Folding U_QBS09_Foregrip_Potato U_QBS09_Foregrip_Stubby U_QBS09_Foregrip_Vertical" },
			{ "U_SAIGA_20K", "U_Saiga_20k_ACOG U_Saiga_20k_ATN_Thor U_Saiga_20k_CantedIronSights U_Saiga_20k_Compact4x U_Saiga_20k_CP1_Prismatic U_Saiga_20k_Flashlight U_Saiga_20k_GreenLaser U_Saiga_20k_IRNV U_Saiga_20k_M145 U_Saiga_20k_Magnifier U_Saiga_20k_PEQ15 U_Saiga_20k_PKA U_Saiga_20k_PSO-1 U_Saiga_20k_Targetpointer U_Saiga_20k_TriBeam U_Saiga_20k_Foregrip_Angled U_Saiga_20k_Foregrip_Ergo U_Saiga_20k_Foregrip_Folding U_Saiga_20k_Foregrip_Potato U_Saiga_20k_Foregrip_Stubby U_Saiga_20k_Foregrip_Vertical" },
			{ "U_SPAS12", "" },
			{ "U_USAS-12_SP", "U_USAS-12_SP_CP1_Prismatic U_USAS-12_SP_Foregrip_Ergo" },
			{ "U_UTAS", "U_UTAS_ACOG U_UTAS_ATN_Thor U_UTAS_CantedIronSights U_UTAS_Compact4X U_UTAS_CP1_Prismatic U_UTAS_FlashLight U_UTAS_GreenLaser U_UTAS_IRNV U_UTAS_M145 U_UTAS_Magnifier U_UTAS_PEQ15 U_UTAS_PKA U_UTAS_PSO-1 U_UTAS_TargetPointer U_UTAS_TriBeam" },
			{ "U_A91", "U_A91_Acog U_A91_ATN_Thor U_A91_CantedIronSights U_A91_Compact4X U_A91_CP1_Prismatic U_A91_Flashlight U_A91_GreenLaser U_A91_IRNV U_A91_M145 U_A91_Magnifier U_A91_PEQ15 U_A91_PKA U_A91_PSO-1 U_A91_Target_Pointer U_A91_TriBeam U_A91_Bipod U_A91_Foregrip_Angled U_A91_Foregrip_Ergo U_A91_Foregrip_Folding U_A91_Foregrip_Potato U_A91_Foregrip_Stubby U_A91_Foregrip_Vertical" },
			{ "U_GalilACE52", "U_GalilACE52_ACOG U_GalilACE52_ATN_Thor U_GalilACE52_CantedIronSights U_GalilACE52_Compact4X U_GalilACE52_CP1_Prismatic U_GalilACE52_Flashlight U_GalilACE52_GreenLaser U_GalilACE52_IRNV U_GalilACE52_M145 U_GalilACE52_Magnifier U_GalilACE52_PEQ15 U_GalilACE52_PKA U_GalilACE52_PSO-1 U_GalilACE52_TargetPointer U_GalilACE52_TriBeam U_GalilACE52_Bipod U_GalilACE52_Foregrip_Angled U_GalilACE52_Foregrip_Ergo U_GalilACE52_Foregrip_Folding U_GalilACE52_Foregrip_Potato U_GalilACE52_Foregrip_Stubby U_GalilACE52_Foregrip_Vertical" },
			{ "U_AK5C", "U_AK5C_ACOG U_AK5C_ATN_Thor U_AK5C_CantedIronSights U_AK5C_Compact4X U_AK5C_CP1_Prismatic U_AK5C_Flashlight U_AK5C_GreenLaser U_AK5C_IRNV U_AK5C_M145 U_AK5C_Magnifier U_AK5C_PEQ15 U_AK5C_PKA U_AK5C_PSO-1 U_AK5C_TargetPointer U_AK5C_TriBeam U_AK5C_Bipod U_AK5C_Foregrip_Angled U_AK5C_Foregrip_Ergo U_AK5C_Foregrip_Folding U_AK5C_Foregrip_Potato U_AK5C_Foregrip_Stubby U_AK5C_Foregrip_Vertical" },
			{ "U_G36C", "U_G36C_ACOG U_G36C_ATN_Thor U_G36C_CantedIronSights U_G36C_Compact4X U_G36C_CP1_Prismatic U_G36C_Flashlight U_G36C_GreenLaser U_G36C_IRNV U_G36C_M145 U_G36C_Magnifier U_G36C_PEQ15 U_G36C_PKA U_G36C_PSO-1 U_G36C_Target_Pointer U_G36C_TriBeam U_G36C_Bipod U_G36C_Foregrip_Angled U_G36C_Foregrip_Ergo U_G36C_Foregrip_Folding U_G36C_Foregrip_Potato U_G36C_Foregrip_Stubby U_G36C_Foregrip_Vertical" },
			{ "U_M4A1", "U_M4A1_ACOG U_M4A1_ATN_Thor U_M4A1_CantedIronSights U_M4A1_Compact4X U_M4A1_CP1_Prismatic U_M4A1_Flashlight U_M4A1_GreenLaser U_M4A1_IRNV U_M4A1_M145 U_M4A1_Magnifier U_M4A1_PEQ15 U_M4A1_PKA U_M4A1_PSO-1 U_M4A1_Targetpointer U_M4A1_TriBeam U_M4A1_Bipod U_M4A1_Foregrip_Angled U_M4A1_Foregrip_Ergo U_M4A1_Foregrip_Folding U_M4A1_Foregrip_Potato U_M4A1_Foregrip_Stubby U_M4A1_Foregrip_Vertical" },
			{ "U_SG553LB", "U_SG553LB_Acog U_SG553LB_ATN_Thor U_SG553LB_CantedIronSights U_SG553LB_Compact4X U_SG553LB_CP1_Prismatic U_SG553LB_Flashlight U_SG553LB_GreenLaser U_SG553LB_IRNV U_SG553LB_M145 U_SG553LB_Magnifier U_SG553LB_PEQ15 U_SG553LB_PKA U_SG553LB_PSO-1 U_SG553LB_TargetPointer U_SG553LB_TriBeam U_SG553LB_Bipod U_SG553LB_Foregrip_Angled U_SG553LB_Foregrip_Ergo U_SG553LB_Foregrip_Folding U_SG553LB_Foregrip_Potato U_SG553LB_Foregrip_Stubby U_SG553LB_Foregrip_Vertical" },
			{ "U_AEK971", "U_AEK971_Acog U_AEK971_ATN_Thor U_AEK971_CantedIronSights U_AEK971_Compact4X U_AEK971_CP1_Prismatic U_AEK971_Flashlight U_AEK971_GreenLaser U_AEK971_IRNV U_AEK971_M145 U_AEK971_Magnifier U_AEK971_PEQ15 U_AEK971_PKA U_AEK971_PSO-1 U_AEK971_TargetPointer U_AEK971_TriBeam U_AEK971_Bipod U_AEK971_Foregrip_Angled U_AEK971_Foregrip_Ergo U_AEK971_Foregrip_Folding U_AEK971_Foregrip_Potato U_AEK971_Foregrip_Stubby U_AEK971_Foregrip_Vertical" },
			{ "U_AK12", "U_AK12_ACOG U_AK12_ATN_Thor U_AK12_CantedIronSights U_AK12_Compact4X U_AK12_CP1_Prismatic U_AK12_Flashlight U_AK12_GreenLaser U_AK12_IRNV U_AK12_M145 U_AK12_Magnifier U_AK12_PEQ15 U_AK12_PKA U_AK12_PSO-1 U_AK12_TargetPointer U_AK12_TriBeam U_AK12_Bipod U_AK12_Foregrip_Angled U_AK12_Foregrip_Ergo U_AK12_Foregrip_Folding U_AK12_Foregrip_Potato U_AK12_Foregrip_Stubby U_AK12_Foregrip_Vertical" },
			{ "U_SteyrAug", "U_SteyrAug_ACOG U_SteyrAug_ATN_Thor U_SteyrAug_CantedIronSights U_SteyrAug_Compact4X U_SteyrAug_CP1_Prismatic U_SteyrAug_Flashlight U_SteyrAug_GreenLaser U_SteyrAug_IRNV U_SteyrAug_M145 U_SteyrAug_Magnifier U_SteyrAug_PEQ15 U_SteyrAug_PKA U_SteyrAug_PSO-1 U_SteyrAug_TargetPointer U_SteyrAug_TriBeam U_SteyrAug_Bipod U_SteyrAug_Foregrip_Angled U_SteyrAug_Foregrip_Ergo U_SteyrAug_Foregrip_Folding U_SteyrAug_Foregrip_Potato U_SteyrAug_Foregrip_Stubby U_SteyrAug_Foregrip_Vertical" },
			{ "U_CZ805", "U_CZ805_ACOG U_CZ805_ATN_Thor U_CZ805_CantedIronSights U_CZ805_Compact4X U_CZ805_Coyotee U_CZ805_CP1_Prismatic U_CZ805_EOTech U_CZ805_Flashlight U_CZ805_GreenLaser U_CZ805_IRNV U_CZ805_Kobra U_CZ805_M145 U_CZ805_Magnifier U_CZ805_PEQ15 U_CZ805_PK-AS U_CZ805_PKA U_CZ805_PSO-1 U_CZ805_RX01 U_CZ805_TargetPointer U_CZ805_TriBeam U_CZ805_TruBrite U_CZ805_Bipod U_CZ805_Foregrip_Angled U_CZ805_Foregrip_Ergo U_CZ805_Foregrip_Folding U_CZ805_Foregrip_Potato U_CZ805_Foregrip_Stubby U_CZ805_Foregrip_Vertical" },
			{ "U_FAMAS", "U_FAMAS_Acog U_FAMAS_ATN-Thor U_FAMAS_CantedIronSights U_FAMAS_Compact4X U_FAMAS_CP1_Prismatic U_FAMAS_Flashlight U_FAMAS_GreenLaser U_FAMAS_IRNV U_FAMAS_M145 U_FAMAS_Magnifier U_FAMAS_PEQ15 U_FAMAS_PKA U_FAMAS_PSO-1 U_FAMAS_TargetPointer U_FAMAS_TriBeam U_FAMAS_Bipod U_FAMAS_Foregrip_Angled U_FAMAS_Foregrip_Ergo U_FAMAS_Foregrip_Folding U_FAMAS_Foregrip_Potato U_FAMAS_Foregrip_Stubby U_FAMAS_Foregrip_Vertical" },
			{ "U_M16A4", "U_M16A4_ACOG U_M16A4_ATN_Thor U_M16A4_CantedIronSights U_M16A4_Compact4X U_M16A4_CP1_Prismatic U_M16A4_Flashlight U_M16A4_GreenLaser U_M16A4_IRNV U_M16A4_M145 U_M16A4_Magnifier U_M16A4_PEQ15 U_M16A4_PKA U_M16A4_PSO-1 U_M16A4_TargetPointer U_M16A4_TriBeam U_M16A4_Bipod U_M16A4_Foregrip_Angled U_M16A4_Foregrip_Ergo U_M16A4_Foregrip_Folding U_M16A4_Foregrip_Potato U_M16A4_Foregrip_Stubby U_M16A4_Foregrip_Vertical" },
			{ "U_M416", "U_M416_ACOG U_M416_ATN_Thor U_M416_CantedIronSights U_M416_Compact4X U_M416_Coyotee U_M416_CP1_Prismatic U_M416_EOTech U_M416_Flashlight U_M416_GreenLaser U_M416_IRNV U_M416_Kobra U_M416_M145 U_M416_Magnifier U_M416_PEQ15 U_M416_PK-AS U_M416_PKA U_M416_PSO-1 U_M416_RX01 U_M416_TargetPointer U_M416_TriBeam U_M416_TruBrite U_M416_Bipod U_M416_Foregrip_Angled U_M416_Foregrip_Ergo U_M416_Foregrip_Folding U_M416_Foregrip_Potato U_M416_Foregrip_Stubby U_M416_Foregrip_Vertical" },
			{ "U_QBZ951", "U_QBZ951_ACOG U_QBZ951_ATN_Thor U_QBZ951_CantedIronSights U_QBZ951_Compact4X U_QBZ951_Coyotee U_QBZ951_CP1_Prismatic U_QBZ951_EOTech U_QBZ951_Flashlight U_QBZ951_GreenLaser U_QBZ951_IRNV U_QBZ951_Kobra U_QBZ951_M145 U_QBZ951_Magnifier U_QBZ951_PEQ15 U_QBZ951_PK-AS U_QBZ951_PKA U_QBZ951_PSO-1 U_QBZ951_RX01 U_QBZ951_TargetPointer U_QBZ951_TriBeam U_QBZ951_TruBrite U_QBZ951_Bipod U_QBZ951_Foregrip_Angled U_QBZ951_Foregrip_Ergo U_QBZ951_Foregrip_Folding U_QBZ951_Foregrip_Potato U_QBZ951_Foregrip_Stubby U_QBZ951_Foregrip_Vertical" },
			{ "U_SAR21", "U_SAR21_Acog U_SAR21_ATN_Thor U_SAR21_CantedIronSights U_SAR21_Compact4x U_SAR21_Coyotee U_SAR21_CP1_Prismatic U_SAR21_EOTech U_SAR21_Flashlight U_SAR21_GreenLaser U_SAR21_IRNV U_SAR21_Kobra U_SAR21_M145 U_SAR21_Magnifier U_SAR21_PEQ15 U_SAR21_PK-AS U_SAR21_PKA U_SAR21_PSO-1 U_SAR21_RX01 U_SAR21_TargetPointer U_SAR21_TriBeam U_SAR21_TruBrite U_SAR21_Bipod U_SAR21_Foregrip_Angled U_SAR21_Foregrip_Ergo U_SAR21_Foregrip_Folding U_SAR21_Foregrip_Potato U_SAR21_Foregrip_Stubby U_SAR21_Foregrip_Vertical" },
			{ "U_SCAR-H", "U_SCAR-H_Acog U_SCAR-H_ATN-Thor U_SCAR-H_CantedIronSights U_SCAR-H_Compact4X U_SCAR-H_CP1_Prismatic U_SCAR-H_Flashlight U_SCAR-H_GreenLaser U_SCAR-H_IRNV U_SCAR-H_M145 U_SCAR-H_Magnifier U_SCAR-H_PEQ15 U_SCAR-H_PKA U_SCAR-H_PSO-1 U_SCAR-H_TargetPointer U_SCAR-H_TriBeam U_SCAR-H_Bipod U_SCAR-H_Foregrip_Angled U_SCAR-H_Foregrip_Ergo U_SCAR-H_Foregrip_Folding U_SCAR-H_Foregrip_Potato U_SCAR-H_Foregrip_Stubby U_SCAR-H_Foregrip_Vertical" },
			{ "U_M240", "U_M240_ACOG U_M240_ATN_Thor U_M240_Compact4X U_M240_CP1_Prismatic U_M240_Flashlight U_M240_GreenLaser U_M240_IRNV U_M240_M145 U_M240_Magnifier U_M240_PEQ15 U_M240_PKA U_M240_PSO-1 U_M240_TargetPointer U_M240_TriBeam U_M240_Bipod U_M240_Foregrip_Angled U_M240_Foregrip_Ergo U_M240_Foregrip_Folding U_M240_Foregrip_Potato U_M240_Foregrip_Stubby U_M240_Foregrip_Vertical" },
			{ "U_M249", "U_M249_Acog U_M249_ATN_Thor U_M249_Compact4X U_M249_CP1_Prismatic U_M249_Flashlight U_M249_GreenLaser U_M249_IRNV U_M249_M145 U_M249_Magnifier U_M249_PEQ15 U_M249_PKA U_M249_PSO-1 U_M249_Targetpointer U_M249_TriBeam U_M249_Bipod U_M249_Foregrip_Angled U_M249_Foregrip_Ergo U_M249_Foregrip_Folding U_M249_Foregrip_Potato U_M249_Foregrip_Stubby U_M249_Foregrip_Vertical" },
			{ "U_MG4", "U_MG4_ACOG U_MG4_ATN_Thor U_MG4_Compact4X U_MG4_CP1_Prismatic U_MG4_Flashlight U_MG4_GreenLaser U_MG4_IRNV U_MG4_M145 U_MG4_Magnifier U_MG4_PEQ15 U_MG4_PKA U_MG4_PSO-1 U_MG4_TargetPointer U_MG4_TriBeam U_MG4_Bipod U_MG4_Foregrip_Angled U_MG4_Foregrip_Ergo U_MG4_Foregrip_Folding U_MG4_Foregrip_Potato U_MG4_Foregrip_Stubby U_MG4_Foregrip_Vertical" },
			{ "U_Pecheneg", "U_Pecheneg_Acog U_Pecheneg_ATN_Thor U_Pecheneg_Compact4X U_Pecheneg_CP1_Prismatic U_Pecheneg_Flashlight U_Pecheneg_GreenLaser U_Pecheneg_IRNV U_Pecheneg_M145 U_Pecheneg_Magnifier U_Pecheneg_PEQ15 U_Pecheneg_PKA U_Pecheneg_PSO-1 U_Pecheneg_Target_Pointer U_Pecheneg_TriBeam U_Pecheneg_Bipod U_Pecheneg_Foregrip_Angled U_Pecheneg_Foregrip_Ergo U_Pecheneg_Foregrip_Folding U_Pecheneg_Foregrip_Potato U_Pecheneg_Foregrip_Stubby U_Pecheneg_Foregrip_Vertical" },
			{ "U_QBB95", "U_QBB-95_ACOG U_QBB-95_ATN_Thor U_QBB-95_Compact4X U_QBB-95_CP1_Prismatic U_QBB-95_Flashlight U_QBB-95_GreenLaser U_QBB-95_IRNV U_QBB-95_M145 U_QBB-95_Magnifier U_QBB-95_PEQ15 U_QBB-95_PKA U_QBB-95_PSO-1 U_QBB-95_TargetPointer U_QBB-95_TriBeam U_QBB-95_Bipod U_QBB-95_Foregrip_Angled U_QBB-95_Foregrip_Ergo U_QBB-95_Foregrip_Folding U_QBB-95_Foregrip_Potato U_QBB-95_Foregrip_Stubby U_QBB-95_Foregrip_Vertical" },
			{ "U_Type88", "U_Type88_Acog U_Type88_ATN_Thor U_Type88_Compact4x U_Type88_CP1_Prismatic U_Type88_Flashlight U_Type88_GreenLaser U_Type88_IRNV U_Type88_M145 U_Type88_Magnifier U_Type88_PEQ15 U_Type88_PKA U_Type88_PSO-1 U_Type88_TargetPointer U_Type88_TriBeam U_Type88_Bipod U_Type88_Foregrip_Angled U_Type88_Foregrip_Ergo U_Type88_Foregrip_Folding U_Type88_Foregrip_Potato U_Type88_Foregrip_Stubby U_Type88_Foregrip_Vertical" },
			{ "U_Ultimax", "U_Ultimax_ACOG U_Ultimax_ATN_Thor U_Ultimax_Compact4x U_Ultimax_CP1_Prismatic U_Ultimax_Flashlight U_Ultimax_GreenLaser U_Ultimax_IRNV U_Ultimax_M145 U_Ultimax_Magnifier U_Ultimax_PEQ15 U_Ultimax_PKA U_Ultimax_PSO-1 U_Ultimax_Targetpointer U_Ultimax_TriBeam U_Ultimax_Bipod U_Ultimax_Foregrip_Angled U_Ultimax_Foregrip_Ergo U_Ultimax_Foregrip_Folding U_Ultimax_Foregrip_Potato U_Ultimax_Foregrip_Stubby U_Ultimax_Foregrip_Vertical" },
			{ "U_MK11", "U_Mk11_ACOG U_Mk11_ATN_Thor U_Mk11_CantedIronSights U_Mk11_Compact4X U_Mk11_CP1_Prismatic U_Mk11_Flashlight U_Mk11_GreenLaser U_Mk11_IRNV U_Mk11_M145 U_Mk11_Magnifier U_Mk11_PEQ15 U_Mk11_PKA U_Mk11_PSO-1 U_Mk11_TargetPointer U_Mk11_TriBeam U_Mk11_Bipod U_Mk11_Foregrip_Angled U_Mk11_Foregrip_Ergo U_Mk11_Foregrip_Folding U_Mk11_Foregrip_Potato U_Mk11_Foregrip_Stubby U_Mk11_Foregrip_Vertical" },
			{ "U_M39EBR", "U_M39EBR_Acog U_M39EBR_ATN_Thor U_M39EBR_CantedIronSights U_M39EBR_Compact4X U_M39EBR_CP1_Prismatic U_M39EBR_Flashlight U_M39EBR_GreenLaser U_M39EBR_IRNV U_M39EBR_M145 U_M39EBR_Magnifier U_M39EBR_PEQ15 U_M39EBR_PKA U_M39EBR_PSO-1 U_M39EBR_Target_pointer U_M39EBR_TriBeam U_M39EBR_Bipod U_M39EBR_Foregrip_Angled U_M39EBR_Foregrip_Ergo U_M39EBR_Foregrip_Folding U_M39EBR_Foregrip_Potato U_M39EBR_Foregrip_Stubby U_M39EBR_Foregrip_Vertical" },
			{ "U_QBU88", "U_QBU88_ACOG U_QBU88_ATN_Thor U_QBU88_CantedIronSights U_QBU88_Compact4X U_QBU88_CP1_Prismatic U_QBU88_Flashlight U_QBU88_GreenLaser U_QBU88_IRNV U_QBU88_M145 U_QBU88_Magnifier U_QBU88_PEQ15 U_QBU88_PKA U_QBU88_PSO-1 U_QBU88_TargetPointer U_QBU88_TriBeam U_QBU88_Bipod U_QBU88_Foregrip_Angled U_QBU88_Foregrip_Ergo U_QBU88_Foregrip_Folding U_QBU88_Foregrip_Potato U_QBU88_Foregrip_Stubby U_QBU88_Foregrip_Vertical" },
			{ "U_RFB_SP", "U_RFB_Acog U_RFB_ATN_Thor U_RFB_CantedIronSights U_RFB_Compact4x U_RFB_CP1_Prismatic U_RFB_Flashlight U_RFB_GreenLaser U_RFB_IRNV U_RFB_M145 U_RFB_Magnifier U_RFB_PEQ15 U_RFB_PKA U_RFB_PSO-1 U_RFB_TargetPointer U_RFB_TriBeam U_RFB_Bipod U_RFB_Foregrip_Angled U_RFB_Foregrip_Ergo U_RFB_Foregrip_Folding U_RFB_Foregrip_Potato U_RFB_Foregrip_Stubby U_RFB_Foregrip_Vertical" },
			{ "U_SCAR-HSV", "U_SCAR-HSV_Acog U_SCAR-HSV_ATN-Thor U_SCAR-HSV_CantedIronSights U_SCAR-HSV_Compact4X U_SCAR-HSV_CP1_Prismatic U_SCAR-HSV_Flashlight U_SCAR-HSV_GreenLaser U_SCAR-HSV_IRNV U_SCAR-HSV_M145 U_SCAR-HSV_Magnifier U_SCAR-HSV_PEQ15 U_SCAR-HSV_PKA U_SCAR-HSV_PSO-1 U_SCAR-HSV_TargetPointer U_SCAR-HSV_TriBeam U_SCAR-HSV_Bipod U_SCAR-HSV_Foregrip_Angled U_SCAR-HSV_Foregrip_Ergo U_SCAR-HSV_Foregrip_Folding U_SCAR-HSV_Foregrip_Potato U_SCAR-HSV_Foregrip_Stubby U_SCAR-HSV_Foregrip_Vertical" },
			{ "U_SVD12", "U_SVD12_ACOG U_SVD12_ATN_Thor U_SVD12_CantedIronSights U_SVD12_Compact4X U_SVD12_CP1_Prismatic U_SVD12_Flashlight U_SVD12_GreenLaser U_SVD12_IRNV U_SVD12_M145 U_SVD12_Magnifier U_SVD12_PEQ15 U_SVD12_PKA U_SVD12_PSO-1 U_SVD12_TargetPointer U_SVD12_TriBeam U_SVD12_Bipod U_SVD12_Foregrip_Angled U_SVD12_Foregrip_Ergo U_SVD12_Foregrip_Folding U_SVD12_Foregrip_Potato U_SVD12_Foregrip_Stubby U_SVD12_Foregrip_Vertical" },
			{ "U_SRS", "U_SRS_ACOG U_SRS_ATN_Thor U_SRS_Ballistic_Scope U_SRS_CantedIronSights U_SRS_CL6X U_SRS_Compact4X U_SRS_Coyotee U_SRS_CP1_Prismatic U_SRS_EOTech U_SRS_Flashlight U_SRS_GreenLaser U_SRS_IRNV U_SRS_Kobra U_SRS_M145 U_SRS_PEQ15 U_SRS_PK-AS U_SRS_PKA U_SRS_PKS-07 U_SRS_PSO-1 U_SRS_Rifle_Scope U_SRS_RX01 U_SRS_Storm U_SRS_TargetPointer U_SRS_TriBeam U_SRS_TruBrite U_SRS_VariableZoom U_SRS_VisionKing U_SRS_Bipod" },
			{ "U_FY-JS", "U_FY-JS_ACOG U_FY-JS_ATN_Thor U_FY-JS_Ballistic_Scope U_FY-JS_CantedIronSights U_FY-JS_CL6X U_FY-JS_Compact4X U_FY-JS_Coyotee U_FY-JS_CP1_Prismatic U_FY-JS_EOTech U_FY-JS_Flashlight U_FY-JS_GreenLaser U_FY-JS_IRNV U_FY-JS_Kobra U_FY-JS_M145 U_FY-JS_PEQ15 U_FY-JS_PK-AS U_FY-JS_PKA U_FY-JS_PKS-07 U_FY-JS_PSO-1 U_FY-JS_Rifle_Scope U_FY-JS_RX01 U_FY-JS_Storm U_FY-JS_Target_Pointer U_FY-JS_TriBeam U_FY-JS_TruBrite U_FY-JS_VariableZoom U_FY-JS_VisionKing U_FY-JS_Bipod" },
			{ "U_M82A3_SP", "U_M82A3_SP_Storm U_M82A3_SP_Bipod" },
			{ "U_Scout", "U_Scoutelite_Acog U_Scoutelite_ATN_Thor U_Scoutelite_CantedIronSights U_Scoutelite_Compact4X U_Scoutelite_Coyotee U_Scoutelite_CP1_Prismatic U_Scoutelite_EOTech U_Scoutelite_Flashlight U_Scoutelite_GreenLaser U_Scoutelite_IRNV U_Scoutelite_Kobra U_Scoutelite_M145 U_Scoutelite_PEQ15 U_Scoutelite_PK-AS U_Scoutelite_PKA U_Scoutelite_PSO-1 U_Scoutelite_RX01 U_Scoutelite_Storm U_Scoutelite_TargetPointer U_Scoutelite_TriBeam U_Scoutelite_TruBrite U_Scoutelite_VariableZoom U_Scoutelite_Bipod" },
			{ "U_SV98", "U_SV98_Acog U_SV98_ATN_Thor U_SV98_Ballistic_scope U_SV98_CantedIronSights U_SV98_CL6X U_SV98_Compact4X U_SV98_Coyotee U_SV98_CP1_Prismatic U_SV98_Eotech U_SV98_Flashlight U_SV98_GreenLaser U_SV98_IRNV U_SV98_Kobra U_SV98_M145 U_SV98_PEQ15 U_SV98_PK-AS U_SV98_PKA U_SV98_PKS-07 U_SV98_PSO-1 U_SV98_Rifle_scope U_SV98_RX_01 U_SV98_Storm U_SV98_Target_Pointer U_SV98_TriBeam U_SV98_TruBrite U_SV98_VariableZoom U_SV98_VisionKing U_SV98_Bipod" },
		};

		struct key_alias
		{
			std::string_view key;
			part slot;
			std::string_view endings; // normalized id endings that name it, separated by spaces
		};
		// "pkas" before "pka" does not matter: a match is on the whole ending ("...pkas" does not end in "pka").
		constexpr key_alias keys[] = {
			{ "rx01", part::scope, "rx01" },
			{ "coyote", part::scope, "coyotee coyote" },
			{ "kobra", part::scope, "kobra" },
			{ "pkas", part::scope, "pkas" },
			{ "holo", part::scope, "eotech" },
			{ "trubrite", part::scope, "trubrite" },
			{ "cp1", part::scope, "cp1prismatic" },
			{ "m145", part::scope, "m145" },
			{ "pka", part::scope, "pka" },
			{ "acog", part::scope, "acog" },
			{ "pso1", part::scope, "pso1" },
			{ "compact4x", part::scope, "compact4x" },
			{ "cl6x", part::scope, "cl6x" },
			{ "visionking", part::scope, "visionking" },
			{ "variable", part::scope, "variablezoom" },
			{ "rifle", part::scope, "riflescope" },
			{ "pks07", part::scope, "pks07" },
			{ "ballistic", part::scope, "ballisticscope" },
			{ "irnv", part::scope, "irnv" },
			{ "thor", part::scope, "atnthor" },
			{ "magnifier", part::magnifier, "magnifier" },
			{ "laser", part::accessory, "targetpointer" },
			{ "greenlaser", part::accessory, "greenlaser" },
			{ "flashlight", part::accessory, "flashlight" },
			{ "tribeam", part::accessory, "tribeam" },
			{ "peq15", part::accessory, "peq15" },
			{ "combo", part::accessory, "pistolcombo" },
			{ "canted", part::accessory, "cantedironsights" },
			{ "rangefinder", part::accessory, "storm" },
			{ "vertical", part::grip, "foregripvertical" },
			{ "angled", part::grip, "foregripangled" },
			{ "folding", part::grip, "foregripfolding" },
			{ "stubby", part::grip, "foregripstubby" },
			{ "potato", part::grip, "foregrippotato" },
			{ "ergo", part::grip, "foregripergo" },
			{ "bipod", part::grip, "bipod" },
		};

		const key_alias* alias_of(std::string_view key)
		{
			for (const key_alias& entry : keys)
			{
				if (entry.key == key)
				{
					return &entry;
				}
			}
			return nullptr;
		}

		const gun_kit* kit_of(std::string_view gun)
		{
			for (const gun_kit& entry : kits)
			{
				if (entry.gun == gun)
				{
					return &entry;
				}
			}
			return nullptr;
		}

		// Calls f(word) for each space-separated word.
		template <typename F>
		void each_word(std::string_view text, F&& f)
		{
			while (!text.empty())
			{
				const std::size_t space = text.find(' ');
				const std::string_view word = text.substr(0, space);
				if (!word.empty())
				{
					f(word);
				}
				text = space == std::string_view::npos ? std::string_view{} : text.substr(space + 1);
			}
		}

		bool ends_with(std::string_view text, std::string_view ending)
		{
			return text.size() >= ending.size() && text.substr(text.size() - ending.size()) == ending;
		}
	}

	std::string normalized(std::string_view text)
	{
		std::string out;
		for (const char c : text)
		{
			if (std::isalnum(static_cast<unsigned char>(c)))
			{
				out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			}
		}
		return out;
	}

	bool part_of(std::string_view key, part& out)
	{
		const key_alias* entry = alias_of(key);
		if (!entry)
		{
			return false;
		}
		out = entry->slot;
		return true;
	}

	std::string attachment_id(std::string_view gun, std::string_view key)
	{
		const gun_kit* entry = kit_of(gun);
		const key_alias* alias = alias_of(key);
		if (!entry || !alias)
		{
			return {};
		}
		std::string found;
		each_word(entry->ids, [&](std::string_view id) {
			if (!found.empty())
			{
				return;
			}
			const std::string flat = normalized(id);
			each_word(alias->endings, [&](std::string_view ending) {
				if (found.empty() && ends_with(flat, ending))
				{
					found = id;
				}
			});
		});
		return found;
	}

	bool known_gun(std::string_view gun)
	{
		return kit_of(gun) != nullptr;
	}

	std::vector<std::string> kit(std::string_view gun, std::string_view scope, std::string_view magnifier, std::string_view accessory,
		std::string_view grip)
	{
		std::vector<std::string> ids;
		for (const std::string_view key : { scope, magnifier, accessory, grip })
		{
			if (std::string id = attachment_id(gun, key); !id.empty())
			{
				ids.push_back(std::move(id));
			}
		}
		return ids;
	}

	std::string_view gun_row_of(std::string_view setting)
	{
		for (const std::string_view row : { std::string_view("crate_primary"), std::string_view("crate_secondary") })
		{
			if (setting.size() > row.size() + 1 && setting.substr(0, row.size()) == row && setting[row.size()] == '_')
			{
				const std::string_view rest = setting.substr(row.size() + 1);
				if (rest == "scope" || rest == "magnifier" || rest == "accessory" || rest == "grip")
				{
					return row;
				}
			}
		}
		return {};
	}

	bool choice_allowed(std::string_view setting, std::string_view value, std::string_view picked_gun, std::string_view gun_in_hand)
	{
		if (gun_row_of(setting).empty() || value == "none")
		{
			return true;
		}
		const std::string_view gun = picked_gun.empty() || picked_gun == "keep" ? gun_in_hand : picked_gun;
		if (!known_gun(gun))
		{
			return true;
		}
		return !attachment_id(gun, value).empty();
	}
}
