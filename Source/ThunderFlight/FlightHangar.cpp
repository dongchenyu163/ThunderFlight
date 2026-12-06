#include "FlightHangar.h"
#include "FlightCombat.h"
#include "ThunderHUD.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Crc.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
constexpr EArmWeapon Mains[] = {EArmWeapon::Pulse, EArmWeapon::Fan, EArmWeapon::Lance};
constexpr EArmWeapon Subs[] = {EArmWeapon::None, EArmWeapon::Seeker, EArmWeapon::Plasma, EArmWeapon::Arc};
constexpr int32 GunWeight[] = {0, 20, 22, 16, 26, 16, 26};
constexpr int32 GunPower[] = {0, 22, 20, 18, 28, 18, 28};
constexpr int32 ModuleWeight[] = {0, 10, 8, 8, 14};
constexpr int32 ModulePower[] = {0, 12, 9, 8, 16};
const TCHAR* ModuleNames[] = {TEXT("空挂点"), TEXT("散热片"), TEXT("稳定器"), TEXT("锁定模块"), TEXT("护盾发生器")};
const TCHAR* ModuleHints[] = {TEXT("留出重量与供电给其他挂点。"), TEXT("提高持续散热速度。"), TEXT("稳定射击，提高射线控制。"), TEXT("提高追踪弹锁定性能。"),
	TEXT("32 点护盾优先吸收伤害。出击时充满；途中拆装保留余量，首次加装从零开始。重量 14，供电 16。")};
const TCHAR* WeaponHints[] = {TEXT("留空可释放重量和供电。"), TEXT("平行快弹，适合持续压制正前方。"), TEXT("近距离三束扇射，可集中命中。"),
	TEXT("离架后追踪目标，适合处理侧翼。"), TEXT("穿透纵队，适合对准旗舰的暴露窗口。"), TEXT("双侧斜射，在邻近敌机间跳跃。"), TEXT("慢速重弹，适合等待敌群聚拢再发射。")};
const TCHAR* SkillHints[] = {TEXT("侧滑改变射击位置。"), TEXT("诱饵干扰敌方火力，给自己留出转向时间。"), TEXT("立即降低机体热量，重开爆发窗口。")};
const TCHAR* ArchiveSlots[] = {TEXT("ThunderFlight_Archive_A"), TEXT("ThunderFlight_Archive_B")};
constexpr int32 ArchiveMagic = 0x54464131, ArchiveVersion = 1, MaxArchive = 16 * 1024 * 1024;
int32 Wrap(int32 Value, int32 Count) { return (Value + Count) % Count; }
int32 GunIndex(EArmWeapon Weapon) { return static_cast<int32>(Weapon); }
bool IsMain(EArmWeapon Gun) { return Gun == EArmWeapon::Pulse || Gun == EArmWeapon::Lance || Gun == EArmWeapon::Fan; }
bool ValidGun(EArmWeapon Gun) { return GunIndex(Gun) < UE_ARRAY_COUNT(GunWeight); }
FString PartCost(int32 Value) { return FString::Printf(TEXT("%d 零件"), Value); }
bool SaneFit(const FHangarLoadout& Fit)
{
	return ValidGun(Fit.Guns[0]) && ValidGun(Fit.Guns[1]) && ValidGun(Fit.Guns[2]) &&
		Fit.Skill >= 0 && Fit.Skill < 3 && static_cast<uint8>(Fit.School) < 3 &&
		Fit.Modules[0] >= 0 && Fit.Modules[0] < UE_ARRAY_COUNT(ModuleWeight) && Fit.Modules[1] >= 0 && Fit.Modules[1] < UE_ARRAY_COUNT(ModuleWeight);
}
}

const TCHAR* FFlightHangar::SkillName(int32 I)
{
	const TCHAR* Names[] = {TEXT("侧滑"), TEXT("诱饵"), TEXT("主动排热")};
	return Names[FMath::Clamp(I, 0, 2)];
}
const TCHAR* FFlightHangar::SchoolName(EArmAffix School)
{
	const TCHAR* Names[] = {TEXT("校准"), TEXT("爆破"), TEXT("电弧")};
	return Names[FMath::Clamp(static_cast<int32>(School), 0, 2)];
}
FHangarBudget FFlightHangar::Budget(const FHangarLoadout& D) const
{
	FHangarBudget B{D.bVector ? 18 : 12, (D.bVector ? 18 : 12) + 4, D.bLight ? 77 : 100, D.bLight ? 82 : 100};
	for (const auto Gun : D.Guns) { B.Weight += GunWeight[GunIndex(Gun)]; B.Power += GunPower[GunIndex(Gun)]; }
	for (int32 M : D.Modules) { B.Weight += ModuleWeight[M]; B.Power += ModulePower[M]; }
	return B;
}
FString FFlightHangar::Problem(const FHangarLoadout& D) const
{
	if (!SaneFit(D)) return TEXT("配装数据无效");
	if (!IsMain(D.Guns[0]) || IsMain(D.Guns[1]) || IsMain(D.Guns[2])) return TEXT("请选择与挂点匹配的武器");
	for (auto Gun : D.Guns)
		if (Gun != EArmWeapon::None && Rank[GunIndex(Gun)] == 0) return FString::Printf(TEXT("尚未收藏%s"), FFlightArmory::WeaponName(Gun));
	if (D.Guns[1] != EArmWeapon::None && D.Guns[1] == D.Guns[2]) return TEXT("同一件副武器只能占一个挂点");
	if (D.Modules[0] && D.Modules[0] == D.Modules[1]) return TEXT("同一件功能模块只能安装一次");
	if (!Skills[D.Skill]) return TEXT("尚未习得该技能");
	const auto B = Budget(D);
	if (B.Weight > B.WeightLimit || B.Power > B.PowerLimit)
		return FString::Printf(TEXT("超出预算  ·  超重 %d  /  超额供电 %d"), FMath::Max(0, B.Weight - B.WeightLimit), FMath::Max(0, B.Power - B.PowerLimit));
	return {};
}
void FFlightHangar::Cycle(FHangarLoadout& D, int32 Row, int32 Delta) const
{
	if (Row == 0) D.bLight = !D.bLight;
	else if (Row == 1) D.bVector = !D.bVector;
	else if (Row >= 2 && Row <= 4)
	{
		const auto* Pool = Row == 2 ? Mains : Subs;
		const int32 Count = Row == 2 ? UE_ARRAY_COUNT(Mains) : UE_ARRAY_COUNT(Subs);
		int32 I = 0;
		while (I < Count && Pool[I] != D.Guns[Row - 2]) ++I;
		D.Guns[Row - 2] = Pool[Wrap(I + Delta, Count)];
	}
	else if (Row == 5 || Row == 6) D.Modules[Row - 5] = Wrap(D.Modules[Row - 5] + Delta, UE_ARRAY_COUNT(ModuleWeight));
	else if (Row == 7) D.Skill = Wrap(D.Skill + Delta, 3);
	else if (Row == 8) D.School = static_cast<EArmAffix>(Wrap(static_cast<int32>(D.School) + Delta, 3));
}
FString FFlightHangar::Improve(const FHangarLoadout& D, int32 Row)
{
	if (Row < 2 || Row > 4 || D.Guns[Row - 2] == EArmWeapon::None) return TEXT("请先选中一件武器");
	const int32 I = GunIndex(D.Guns[Row - 2]);
	if (Rank[I] >= 3) return TEXT("该武器已达到 Mk.3");
	const int32 Cost = Rank[I] == 2 ? 28 : Rank[I] == 1 ? 16 : 32;
	if (Parts < Cost) return FString::Printf(TEXT("需要 %s，已入库 %d"), *PartCost(Cost), Parts);
	Parts -= Cost;
	++Rank[I];
	if (Rank[I] == 3 && IsMain(D.Guns[Row - 2])) Branch[I] = EArmPath::Focus;
	return FString::Printf(TEXT("永久入库  ·  %s Mk.%d"), FFlightArmory::WeaponName(D.Guns[Row - 2]), Rank[I]);
}
FString FFlightHangar::ToggleBranch(const FHangarLoadout& D, int32 Row)
{
	if (Row != 2 || Rank[GunIndex(D.Guns[0])] != 3) return TEXT("主炮达到 Mk.3 后可切换分支");
	auto& B = Branch[GunIndex(D.Guns[0])];
	B = B == EArmPath::Focus ? EArmPath::Array : EArmPath::Focus;
	return B == EArmPath::Focus ? TEXT("已装聚束分支") : TEXT("已装阵列分支");
}
FString FFlightHangar::RegisterWeapon(EArmWeapon Gun)
{
	if (Gun == EArmWeapon::None || !ValidGun(Gun) || Rank[GunIndex(Gun)] > 0) return {};
	Rank[GunIndex(Gun)] = 1;
	return FString::Printf(TEXT("%s Mk.1"), FFlightArmory::WeaponName(Gun));
}
FString FFlightHangar::RegisterSkill(int32 I)
{
	if (I < 0 || I > 2 || Skills[I]) return {};
	Skills[I] = true;
	return SkillName(I);
}
void FFlightHangar::MakeSlots(const FHangarLoadout& D, FFlightGunSlot (&Out)[3]) const
{
	for (int32 I = 0; I < 3; ++I)
	{
		const auto Gun = D.Guns[I];
		Out[I] = {Gun, Rank[GunIndex(Gun)], Branch[GunIndex(Gun)]};
	}
}
void FFlightHangar::FillEditor(FThunderHUDState& H, const FHangarLoadout& D, const FHangarLoadout& Applied,
	int32 Row, const FFlightArmory* SortieArmory) const
{
	const auto B = Budget(D);
	const auto Installed = Budget(Applied);
	H.WeightChange = B.Weight - Installed.Weight;
	H.PowerChange = B.Power - Installed.Power;
	H.FirePreview.Reset();
	H.HeatPreview.Reset();
	H.FitRow = Row; H.Weight = B.Weight; H.Power = B.Power; H.WeightLimit = B.WeightLimit; H.PowerLimit = B.PowerLimit;
	H.BankedParts = Parts; H.Unlocked = Unlocked;
	H.FrameName = D.bLight ? TEXT("轻型机") : TEXT("标准机");
	H.SkillName = SkillName(D.Skill); H.SchoolName = SchoolName(D.School);
	H.FitRows.Reset(RowCount);
	H.FitRows.Add({TEXT("机体"), H.FrameName});
	H.FitRows.Add({TEXT("引擎"), D.bVector ? TEXT("向量引擎") : TEXT("巡航引擎")});
	const TCHAR* Mounts[] = {TEXT("主炮"), TEXT("左副槽"), TEXT("右副槽")};
	for (int32 Slot = 0; Slot < 3; ++Slot)
	{
		const int32 I = GunIndex(D.Guns[Slot]);
		FString Name = FFlightArmory::WeaponName(D.Guns[Slot]);
		if (I) Name += Rank[I] ? FString::Printf(TEXT("  Mk.%d"), Rank[I]) : TEXT("  ·  未收藏");
		if (Branch[I] != EArmPath::None) Name += Branch[I] == EArmPath::Focus ? TEXT("  聚束") : TEXT("  阵列");
		H.FitRows.Add({Mounts[Slot], Name});
	}
	H.FitRows.Add({TEXT("模块 I"), ModuleNames[D.Modules[0]]}); H.FitRows.Add({TEXT("模块 II"), ModuleNames[D.Modules[1]]});
	H.FitRows.Add({TEXT("主动技能"), H.SkillName + (Skills[D.Skill] ? TEXT("") : TEXT("  ·  未习得"))});
	H.FitRows.Add({TEXT("主专精"), H.SchoolName});
	H.bValidFit = Problem(D).IsEmpty();
	if (Row == 0) H.FitHelp = D.bLight ? TEXT("基础耐久 80。机动更灵敏，重量与供电预算较低。") : TEXT("基础耐久 100。宽裕的预算支持重型挂载。");
	else if (Row == 1) H.FitHelp = D.bVector ? TEXT("更快转向与移动。重量 18，供电 18。") : TEXT("节省挂载预算。重量 12，供电 12。");
	else if (Row >= 2 && Row <= 4)
	{
		const int32 Slot = Row - 2;
		const EArmWeapon Weapon = D.Guns[Slot];
		const int32 I = GunIndex(Weapon);
		H.FitHelp = FString::Printf(TEXT("%s  重量 %d，供电 %d。"), WeaponHints[I], GunWeight[I], GunPower[I]);
		if (I && H.bEditing)
		{
			// Preview the next volley on a copy so checking a mount never advances its counters or RNG.
			FFlightArmory Preview;
			if (SortieArmory) Preview = *SortieArmory;
			else Preview.ConfigureSortie(D.School);
			FFlightGunSlot Slots[3];
			MakeSlots(D, Slots);
			Preview.RefitSortie(Slots, D.School, D.bLight);
			FRandomStream PreviewDice(0);
			TArray<FFlightShotSpec> Volley;
			Preview.MakeVolley(Slot, PreviewDice, Volley);
			float Angle = 0.f;
			for (const auto& Shot : Volley) Angle = FMath::Max(Angle, FMath::Abs(Shot.Yaw));
			if (D.HasModule(2)) Angle *= FlightCombat::StabilizedSpread;
			FString Arc;
			if (Weapon == EArmWeapon::Seeker)
				Arc = FString::Printf(TEXT("锁定半角 %.0f°"), FMath::RadiansToDegrees(FMath::Acos(FlightCombat::LockDot(D.HasModule(3)))));
			else Arc = Angle < .01f ? TEXT("机首直射") : FString::Printf(TEXT("出膛最大偏角 %.1f°"), Angle);
			const float BasePeriod = Preview.Cooldown(Slot);
			const float Interval = FlightCombat::MountCooldown(Slot, BasePeriod);
			H.FirePreview = Arc + (Slot == 0 ? FString::Printf(TEXT("   ·   %.2f 轮/秒"), 1.f / Interval) :
				FString::Printf(TEXT("   ·   冷却 %.2f 秒"), Interval));
			H.HeatPreview = FString::Printf(TEXT("每轮热量 +%.1f   ·   热量 %.0f 锁副槽，降至 %.0f 恢复"),
				FlightCombat::VolleyHeat(Slot, Weapon, BasePeriod), FlightCombat::MaxHeat, FlightCombat::ResumeHeat);
		}
		if (I && H.Phase == EThunderHUDPhase::Briefing)
			H.FitHelp += Rank[I] >= 3 ? (Row == 2 ? TEXT("  B 切换聚束 / 阵列。") : TEXT("  已达最高等级。")) :
				FString::Printf(TEXT("  U %s需 %s。"), Rank[I] ? TEXT("升阶") : TEXT("制造"), *PartCost(Rank[I] == 2 ? 28 : Rank[I] == 1 ? 16 : 32));
	}
	else if (Row <= 6) H.FitHelp = ModuleHints[D.Modules[Row - 5]];
	else if (Row == 7) H.FitHelp = Skills[D.Skill] ? SkillHints[D.Skill] : D.Skill == 1 ? TEXT("击破重装精英可习得诱饵。") : TEXT("击破巡防舰可习得主动排热。");
	else H.FitHelp = TEXT("装有同系武器时获得 1 层基础协同。不同的同系协议可继续叠至 4 层。");
}
void FHangarLoadout::Serialize(FArchive& Ar)
{
	Ar << bLight << bVector;
	for (auto& G : Guns) Ar << G;
	for (auto& M : Modules) Ar << M;
	Ar << Skill << School;
}
void FFlightHangar::Serialize(FArchive& Ar)
{
	Ar << Parts << Unlocked << Sector;
	for (auto& R : Rank) Ar << R;
	for (auto& B : Branch) Ar << B;
	for (auto& S : Skills) Ar << S;
	Fit.Serialize(Ar);
	for (int32 I = 0; I < 3; ++I) { Ar << HasPreset[I]; Presets[I].Serialize(Ar); }
	if (!Ar.IsLoading()) return;
	for (int32 I = 0; I < 7; ++I)
		if (Rank[I] < 0 || Rank[I] > 3 || static_cast<uint8>(Branch[I]) > 2) Ar.SetError();
	if (Parts < 0 || Unlocked < 1 || Unlocked > 4 || Sector < 1 || Sector > Unlocked || !Problem(Fit).IsEmpty()) Ar.SetError();
	for (const auto& P : Presets) if (!SaneFit(P)) Ar.SetError();
}
void FFlightArchive::Encode(TArray<uint8>& Bytes, int64 Generation)
{
	Bytes.Reset();
	FMemoryWriter W(Bytes);
	int32 Magic = ArchiveMagic, Version = ArchiveVersion;
	W << Magic << Version << Generation;
	Hangar.Serialize(W);
	W << InFlight;
	uint32 Check = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	W << Check;
}
bool FFlightArchive::Decode(const TArray<uint8>& Bytes)
{
	if (Bytes.Num() < 24 || Bytes.Num() > MaxArchive) return false;
	FFlightSaveReader R(Bytes);
	uint32 Check = 0;
	R.Seek(Bytes.Num() - sizeof(Check)); R << Check; R.Seek(0);
	if (Check != FCrc::MemCrc32(Bytes.GetData(), Bytes.Num() - sizeof(Check))) return false;
	int32 Magic, Version;
	FFlightArchive Candidate;
	R << Magic << Version << Candidate.Revision;
	if (Magic != ArchiveMagic || Version != ArchiveVersion || Candidate.Revision < 1) return false;
	Candidate.Hangar.Serialize(R);
	if (R.IsError()) return false;
	R << Candidate.InFlight;
	if (R.IsError() || R.Tell() != Bytes.Num() - sizeof(Check)) return false;
	*this = MoveTemp(Candidate);
	return true;
}
bool FFlightArchive::Load()
{
	bool Found = false;
	for (const TCHAR* Slot : ArchiveSlots)
	{
		if (!UGameplayStatics::DoesSaveGameExist(Slot, 0)) continue;
		TArray<uint8> Data;
		FFlightArchive Candidate;
		if (UGameplayStatics::LoadDataFromSlot(Data, Slot, 0) && Candidate.Decode(Data) && Candidate.Revision > Revision)
		{
			*this = MoveTemp(Candidate);
			Found = true;
		}
	}
	return Found;
}
bool FFlightArchive::Commit()
{
	TArray<uint8> Data;
	Encode(Data, Revision + 1);
	if (!UGameplayStatics::SaveDataToSlot(Data, ArchiveSlots[(Revision + 1) % 2], 0)) return false;
	++Revision;
	return true;
}
