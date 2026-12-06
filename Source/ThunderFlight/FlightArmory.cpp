#include "FlightArmory.h"
#include "Serialization/Archive.h"
#include "ThunderHUD.h"

namespace
{
struct FGunData
{
	const TCHAR* Name;
	const TCHAR* Effect;
	EArmAffix School;
	float Period;
	float Speed;
	float Power;
};

const FGunData Guns[] = {
	{TEXT("空挂架"), TEXT(""), EArmAffix::Hull, 0, 0, 0},
	{TEXT("双管脉冲"), TEXT("两束平行快弹，持续压制正前方。"), EArmAffix::Precision, 1.f, 1250.f, 1.f},
	{TEXT("扇翼散射"), TEXT("三束扇形弹幕，近身可多发命中。"), EArmAffix::Blast, 2.1f, 990.f, .81f},
	{TEXT("流星追踪弹"), TEXT("离架后自动转向目标，可追击侧翼。"), EArmAffix::Flux, 2.8f, 740.f, 2.25f},
	{TEXT("离子长矛"), TEXT("高速直线重弹，可连续贯穿三架敌机。"), EArmAffix::Precision, 2.7f, 1620.f, 2.65f},
	{TEXT("侧翼电弧"), TEXT("左右斜射，命中后向附近敌机跳跃。"), EArmAffix::Flux, 2.4f, 1050.f, 1.42f},
	{TEXT("等离子爆弹"), TEXT("发射慢速重弹，炸伤命中点周围敌群。"), EArmAffix::Blast, 3.3f, 650.f, 3.f}
};

const TCHAR* SchoolNames[] = {TEXT("校准"), TEXT("爆破"), TEXT("电弧"), TEXT("生存")};
const TCHAR* AffixNames[] = {TEXT("鹰眼校准镜"), TEXT("高能弹芯"), TEXT("脉冲供弹器"), TEXT("复合机甲")};
const TCHAR* RarityNames[] = {TEXT("精良词缀"), TEXT("稀有词缀"), TEXT("史诗词缀")};
const TCHAR* RelicNames[] = {TEXT("回声弹鼓"), TEXT("桥接继电器"), TEXT("聚变弹仓")};

struct FProtocolData
{
	const TCHAR* Name;
	const TCHAR* Effect;
};

constexpr FProtocolData Protocols[] = {
	{TEXT("弱点校准"), TEXT("两轮主炮命中旗舰暴露核心后，下一轮主炮必定暴击。")},
	{TEXT("贯穿折射"), TEXT("每四轮主炮额外贯穿一架。穿过目标后，弹道转向下一架敌机。")},
	{TEXT("侧滑校射"), TEXT("规避后两轮主炮散布减半、弹速提高 25%。")},
	{TEXT("远距专注"), TEXT("直接命中增伤 30%（航距 ≥560），近距减伤 10%（航距 ≤260）。")},
	{TEXT("脉冲爆圈"), TEXT("每三轮齐射附加一次大范围爆炸，外围伤害为直接命中的 50%。")},
	{TEXT("近爆回收"), TEXT("近身直接击破敌机排出 12 点热量，每 1.5 秒可触发一次。")},
	{TEXT("集束弹头"), TEXT("爆弹分裂成三发扇射，每发保留 65% 伤害，爆炸半径缩小 25%。")},
	{TEXT("破片破甲"), TEXT("带爆区的弹药直接命中未暴露的旗舰或盾航机时，额外增伤 30%。")},
	{TEXT("导电标记"), TEXT("主炮直接命中标记目标；副武器连锁优先寻找该目标，跳距提高 25%。")},
	{TEXT("链末回流"), TEXT("完成至少一次跳跃，主动技能冷却减少 0.8 秒，每 1.5 秒可触发一次。")},
	{TEXT("单体放电"), TEXT("连锁的第一跳找不到邻机时，向直接命中目标补一次 25% 伤害。")},
	{TEXT("短路失能"), TEXT("每三轮有效直击令普通机至少停火 1.2 秒；命中暴露旗舰时本次增伤 25%。")},
	{TEXT("冷却旁路"), TEXT("交火时机体自然散热速率提高 25%。")},
	{TEXT("应急回充"), TEXT("连续 6 秒未受击后，护盾每秒恢复 3 点；每个节点合计最多回充 12 点。")},
	{TEXT("额外侦察"), TEXT("显示分路目标移动与护航情报，立即获得一次额外的协议重抽机会。")},
	{TEXT("轻量改线"), TEXT("机动响应提高 15%，耐久上限减少 10 点。")}
};
static_assert(UE_ARRAY_COUNT(Protocols) == int32(EFlightProtocol::Count));

EArmAffix ProtocolSchool(EFlightProtocol Protocol)
{
	return static_cast<EArmAffix>(int32(Protocol) / 4);
}

const FGunData& Gun(EArmWeapon Kind)
{
	return Guns[static_cast<int32>(Kind)];
}

bool IsSlot(int32 Slot)
{
	return Slot >= 0 && Slot < FFlightArmory::SlotCount;
}

float TierPower(int32 Tier)
{
	return 1.f + .5f * Tier;
}

int32 EchoInterval(int32 Rank)
{
	return Rank >= 2 ? 3 : 4;
}

float EchoScale(int32 Rank)
{
	return FMath::Min(.95f, .70f + .15f * FMath::Max(0, Rank - 2));
}

float ChamberRadius(int32 Rank)
{
	return 95.f + 40.f * (Rank - 1);
}

FString RelicEffect(EArmRelic Kind, int32 Rank)
{
	switch (Kind)
	{
	case EArmRelic::Echo:
		return FString::Printf(TEXT("每%d轮追加一轮 %.0f%% 伤害偏射，全武器射速 -8%%。"),
			EchoInterval(Rank), 100 * EchoScale(Rank));
	case EArmRelic::Relay:
		return FString::Printf(TEXT("每发多跳 %d 个邻近目标，跳伤 55%%，基础攻击 -12%%。"), Rank);
	default:
		return FString::Printf(TEXT("所有弹药附带至少 %.0f 半径爆炸，弹速 -12%%。"), ChamberRadius(Rank));
	}
}

FString SynergyEffect(EArmAffix School, int32 Stacks)
{
	switch (School)
	{
	case EArmAffix::Precision:
		return Stacks >= 4 ? TEXT("暴击穿透 +1，暴击伤害升至 260%。") : TEXT("2 层暴击穿透 +1；4 层暴击伤害 260%。");
	case EArmAffix::Blast:
		return Stacks >= 4 ? TEXT("全弹群伤 65%，爆炸半径扩大。") : TEXT("2 层全弹附带群伤；4 层扩大爆炸并提高群伤。");
	default:
		return Stacks >= 4 ? TEXT("每两轮齐射额外跳电一次。") : TEXT("2 层每三轮跳电；4 层缩短至每两轮。");
	}
}
}

void FFlightArmory::Reset()
{
	*this = FFlightArmory();
}

void FFlightArmory::ConfigureSortie(EArmAffix Specialization)
{
	FFlightGunSlot Mounted[SlotCount];
	for (int32 I = 0; I < SlotCount; ++I) Mounted[I] = Slots[I];
	Reset();
	bSortie = true;
	RefitSortie(Mounted, Specialization, false);
}

void FFlightArmory::RefitSortie(const FFlightGunSlot* NewSlots, EArmAffix NewSchool, bool bLight)
{
	for (int32 I = 0; I < SlotCount; ++I) Slots[I] = NewSlots[I];
	PrimarySchool = NewSchool;
	bLightFrame = bLight;
	UpdateStats();
}

bool FFlightArmory::SchoolEquipped(EArmAffix School) const
{
	for (const FFlightGunSlot& Slot : Slots)
		if (Slot.Kind != EArmWeapon::None && Gun(Slot.Kind).School == School) return true;
	return false;
}

bool FFlightArmory::HasProtocol(EFlightProtocol Protocol) const
{
	return bSortie && Protocol < EFlightProtocol::Count && (ProtocolMask & (1u << uint32(Protocol))) != 0;
}

void FFlightArmory::NotifyDodge()
{
	if (HasProtocol(EFlightProtocol::SlipSight)) SlipVolleys = 2;
}

float FFlightArmory::DirectHit(FFlightShotSpec& Shot, float BaseDamage, float Distance, int32 TargetId,
	bool bExposed, bool bArmored, bool bBoss, float& TargetFireIn)
{
	if (Shot.VolleyId == 0) return BaseDamage;
	const bool bMain = Shot.Kind == Slots[0].Kind;
	if (bMain && HasProtocol(EFlightProtocol::Mark)) MarkedId = TargetId;
	if (bMain && bExposed && HasProtocol(EFlightProtocol::Weakpoint) && Shot.VolleyId > LastWeakVolley)
	{
		LastWeakVolley = Shot.VolleyId;
		WeakHits = FMath::Min(2, WeakHits + 1);
	}
	if (HasProtocol(EFlightProtocol::Refraction) && Shot.Pierce > 0) Shot.TurnRate = FMath::Max(Shot.TurnRate, 220.f);
	if (HasProtocol(EFlightProtocol::ShortCircuit) && Shot.VolleyId > LastShortVolley)
	{
		LastShortVolley = Shot.VolleyId;
		if (++ShortHits >= 3)
		{
			ShortHits = 0;
			if (bExposed) BaseDamage *= 1.25f;
			else if (!bBoss) TargetFireIn = FMath::Max(TargetFireIn, 1.2f);
		}
	}
	if (HasProtocol(EFlightProtocol::LongFocus))
		BaseDamage *= Distance >= 560.f ? 1.3f : Distance <= 260.f ? .9f : 1.f;
	if (HasProtocol(EFlightProtocol::Shrapnel) && bArmored && Shot.SplashRadius > 0) BaseDamage *= 1.3f;
	return BaseDamage;
}

void FFlightArmory::OnDirectKill(const FFlightShotSpec& Shot, float Distance, float Time, float& Heat)
{
	if (Shot.VolleyId && HasProtocol(EFlightProtocol::HeatSalvage) && Distance <= 260.f && Time >= NextHeatRefund && Heat > 0)
	{
		Heat = FMath::Max(0.f, Heat - 12.f);
		NextHeatRefund = Time + 1.5f;
	}
}

void FFlightArmory::OnChainEnd(const FFlightShotSpec& Shot, int32 Hops, float Time, float& SkillCooldown)
{
	if (Shot.VolleyId && Hops > 0 && HasProtocol(EFlightProtocol::ChainReturn) && Time >= NextSkillRefund && SkillCooldown > 0)
	{
		SkillCooldown = FMath::Max(0.f, SkillCooldown - .8f);
		NextSkillRefund = Time + 1.5f;
	}
}

const TCHAR* FFlightArmory::WeaponName(EArmWeapon Kind)
{
	return Gun(Kind).Name;
}

FString FFlightArmory::SlotName(int32 Slot) const
{
	if (!IsSlot(Slot)) return {};
	const FFlightGunSlot& Mount = Slots[Slot];
	FString Name = WeaponName(Mount.Kind);
	if (Mount.Path == EArmPath::Focus) Name += TEXT("·聚束");
	if (Mount.Path == EArmPath::Array) Name += TEXT("·阵列");
	return Name;
}

int32 FFlightArmory::BuildStacks(EArmAffix School) const
{
	if (bSortie)
	{
		if (School == EArmAffix::Hull) return 0;
		int32 Stacks = School == PrimarySchool && SchoolEquipped(School) ? 1 : 0;
		const int32 Start = int32(School) * 4;
		for (int32 I = Start; I < Start + 4; ++I) Stacks += (ProtocolMask >> I) & 1u;
		return FMath::Min(4, Stacks);
	}
	int32 Count = AffixCounts[static_cast<int32>(School)];
	for (const FFlightGunSlot& Mount : Slots)
	{
		if (Mount.Kind != EArmWeapon::None && Gun(Mount.Kind).School == School) ++Count;
	}
	return Count;
}

int32 FFlightArmory::RelicRank(EArmRelic Relic) const
{
	return Relics[static_cast<int32>(Relic)];
}

void FFlightArmory::UpdateStats()
{
	Stats.Attack = (9.f + 1.8f * AffixPower[1]) * (RelicRank(EArmRelic::Relay) ? .88f : 1.f);
	Stats.FireRate = (3.5f + .36f * AffixPower[2]) * (RelicRank(EArmRelic::Echo) ? .92f : 1.f);
	Stats.CritChance = FMath::Min(.85f, .08f + .07f * AffixPower[0]);
	Stats.Armor = 1.5f * AffixPower[3];
	Stats.MaxHP = 100.f + 16.f * AffixPower[3];
	if (bSortie)
	{
		if (bLightFrame) Stats.MaxHP -= 20.f;
		if (HasProtocol(EFlightProtocol::LightFrame)) Stats.MaxHP -= 10.f;
	}
}

float FFlightArmory::Cooldown(int32 Slot) const
{
	if (!IsSlot(Slot) || Slots[Slot].Kind == EArmWeapon::None) return TNumericLimits<float>::Max();
	return Gun(Slots[Slot].Kind).Period / FMath::Max(.1f, Stats.FireRate);
}

void FFlightArmory::MakeVolley(int32 Slot, FRandomStream& Random, TArray<FFlightShotSpec>& Out)
{
	if (!IsSlot(Slot) || Slots[Slot].Kind == EArmWeapon::None) return;
	const FFlightGunSlot& Mount = Slots[Slot];
	const FGunData& Data = Gun(Mount.Kind);
	const int32 Precision = BuildStacks(EArmAffix::Precision);
	const int32 Blast = BuildStacks(EArmAffix::Blast);
	const int32 Flux = BuildStacks(EArmAffix::Flux);
	const uint32 Volley = bSortie ? ++WeaponVolleys[int32(Mount.Kind)] : ++Volleys[Slot];
	const bool bFocused = Mount.Path == EArmPath::Focus;
	const bool bArray = Mount.Path == EArmPath::Array;

	FFlightShotSpec Base;
	Base.VolleyId = bSortie ? ++VolleySerial : 0;
	Base.Kind = Mount.Kind;
	Base.Speed = Data.Speed;
	Base.Damage = Stats.Attack * Data.Power * (1.f + .25f * (Mount.Rank - 1));
	Base.Pierce = Mount.Kind == EArmWeapon::Lance ? 2 : 0;
	Base.TurnRate = Mount.Kind == EArmWeapon::Seeker ? 270.f : 0.f;
	Base.Chain = Mount.Kind == EArmWeapon::Arc ? 1 : 0;
	Base.Chain += RelicRank(EArmRelic::Relay);
	if (Flux >= 2 && Volley % (Flux >= 4 ? 2u : 3u) == 0) ++Base.Chain;
	if (Base.Chain > 0) Base.ChainRange = 240.f;
	if (Flux >= 4 && bSortie && Base.Chain > 0) ++Base.Chain;
	if (Slot != 0 && HasProtocol(EFlightProtocol::Mark)) Base.ChainRange *= 1.25f;

	if (Mount.Kind == EArmWeapon::Plasma)
	{
		Base.SplashRadius = 155.f;
		Base.SplashScale = .65f;
	}
	if (Blast >= 2) Base.SplashRadius = FMath::Max(Base.SplashRadius, 80.f);
	const int32 Chamber = RelicRank(EArmRelic::Chamber);
	if (Chamber > 0)
	{
		Base.SplashRadius = bSortie && Base.SplashRadius > 0 ? Base.SplashRadius * 1.35f :
			FMath::Max(Base.SplashRadius, ChamberRadius(Chamber));
		Base.Speed *= .88f;
	}
	if (Blast >= 4)
	{
		Base.SplashRadius *= 1.4f;
		Base.SplashScale = FMath::Max(Base.SplashScale, .65f);
	}
	if (bFocused)
	{
		Base.Damage *= 1.25f;
		++Base.Pierce;
	}
	if (bArray) Base.Damage *= .76f;
	const bool bSlip = Slot == 0 && SlipVolleys > 0;
	const bool bWeakpoint = Slot == 0 && WeakHits >= 2;
	const bool bCluster = Mount.Kind == EArmWeapon::Plasma && HasProtocol(EFlightProtocol::Cluster);
	if (bSlip) { --SlipVolleys; Base.Speed *= 1.25f; }
	if (bWeakpoint) WeakHits = 0;
	if (Slot == 0 && Volley % 4 == 0 && HasProtocol(EFlightProtocol::Refraction)) ++Base.Pierce;
	if (Volley % 3 == 0 && HasProtocol(EFlightProtocol::BlastPulse))
	{
		Base.SplashRadius = FMath::Max(180.f, Base.SplashRadius);
		Base.SplashScale = FMath::Max(.5f, Base.SplashScale);
	}
	if (bCluster) { Base.Damage *= .65f; Base.SplashRadius *= .75f; }
	const int32 First = Out.Num();
	auto Emit = [&](float Offset, float Yaw)
	{
		FFlightShotSpec& Shot = Out.Add_GetRef(Base);
		Shot.Offset = Offset;
		Shot.Yaw = bFocused ? Yaw * .55f : Yaw;
		if (bSlip) Shot.Yaw *= .5f;
		Shot.bCritical = bWeakpoint || Random.FRand() < Stats.CritChance;
		if (Shot.bCritical)
		{
			Shot.Damage *= Precision >= 4 ? 2.6f : 2.f;
			if (Precision >= 2) ++Shot.Pierce;
		}
	};
	switch (Mount.Kind)
	{
	case EArmWeapon::Pulse: Emit(-22, 0); Emit(22, 0); break;
	case EArmWeapon::Fan: Emit(-12, -18); Emit(0, 0); Emit(12, 18); break;
	case EArmWeapon::Seeker: Emit(Volley % 2 ? -24 : 24, Volley % 2 ? -8 : 8); break;
	case EArmWeapon::Arc: Emit(-22, -43); Emit(22, 43); break;
	default: Emit(0, 0); break;
	}
	if (bArray)
	{
		Emit(-30, -29);
		Emit(30, 29);
	}
	if (bCluster) { Emit(-13, -18); Emit(13, 18); }
	const int32 Echo = RelicRank(EArmRelic::Echo);
	if (Echo > 0 && Volley % EchoInterval(Echo) == 0)
	{
		const int32 End = Out.Num();
		const float Drift = (Volley / EchoInterval(Echo)) % 2 ? 7.f : -7.f;
		for (int32 I = First; I < End; ++I)
		{
			FFlightShotSpec Copy = Out[I];
			Copy.Yaw += Drift;
			Copy.Damage *= EchoScale(Echo);
			if (bSortie)
			{
				Copy.VolleyId = 0;
				Copy.Chain = 0;
				Copy.SplashRadius = 0;
			}
			Out.Add(Copy);
		}
	}
}

void FFlightArmory::OfferInstall(FRandomStream& Random, int32 Slot)
{
	TArray<EArmWeapon, TInlineAllocator<6>> Candidates;
	for (int32 I = 1; I < UE_ARRAY_COUNT(Guns); ++I)
	{
		const EArmWeapon Kind = static_cast<EArmWeapon>(I);
		bool bMounted = false;
		for (const FFlightGunSlot& Mount : Slots) bMounted |= Mount.Kind == Kind;
		if (!bMounted) Candidates.Add(Kind);
	}
	const EArmWeapon Kind = Candidates[Random.RandRange(0, Candidates.Num() - 1)];
	const FGunData& Data = Gun(Kind);
	FFlightArmReward& Card = Rewards.AddDefaulted_GetRef();
	Card.Type = EArmReward::Install;
	Card.Slot = Slot;
	Card.Weapon = Kind;
	Card.Name = Data.Name;
	Card.BuildTag = SchoolNames[static_cast<int32>(Data.School)];
	if (Slots[Slot].Kind == EArmWeapon::None)
	{
		Card.Rarity = TEXT("装填挂架");
		Card.Description = FString::Printf(TEXT("装入 %d 号空槽。%s"), Slot + 1, Data.Effect);
	}
	else
	{
		Card.Rarity = TEXT("更换武器");
		Card.Description = FString::Printf(TEXT("替换 %d 号槽的 %s Mk.%d。%s"),
			Slot + 1, *SlotName(Slot), Slots[Slot].Rank, Data.Effect);
	}
}

void FFlightArmory::OfferRank(int32 Slot, EArmPath Path)
{
	const FFlightGunSlot& Mount = Slots[Slot];
	FFlightArmReward& Card = Rewards.AddDefaulted_GetRef();
	Card.Type = Path == EArmPath::None ? EArmReward::RankUp : EArmReward::Evolve;
	Card.Slot = Slot;
	Card.Weapon = Mount.Kind;
	Card.Path = Path;
	Card.BuildTag = SchoolNames[static_cast<int32>(Gun(Mount.Kind).School)];
	if (Path == EArmPath::None)
	{
		Card.Name = FString::Printf(TEXT("%s Mk.%d"), *SlotName(Slot), Mount.Rank + 1);
		Card.Description = Mount.Rank == 1 ? TEXT("伤害增加初始值的 25%，下次可选聚束或阵列。") :
			TEXT("伤害增加初始值的 25%，保留已选分支。");
		Card.Rarity = TEXT("升阶");
	}
	else
	{
		const bool bFocus = Path == EArmPath::Focus;
		Card.Name = FString::Printf(TEXT("%s·%s"), WeaponName(Mount.Kind), bFocus ? TEXT("聚束") : TEXT("阵列"));
		Card.Rarity = TEXT("Mk.3 分支");
		Card.Description = bFocus ? TEXT("收窄射角，升阶后单发增伤 25%，额外贯穿一架。") :
			TEXT("升阶后新增左右两束侧射，每发伤害降低 24%。");
	}
}

void FFlightArmory::OfferAffix(FRandomStream& Random, EArmAffix Affix, int32 Level)
{
	const int32 Index = static_cast<int32>(Affix);
	const float Roll = Random.FRand() + FMath::Min(.14f, .012f * FMath::Max(0, Level - 2));
	const int32 Tier = Roll > .87f ? 2 : Roll > .52f ? 1 : 0;
	const float Power = TierPower(Tier);
	FFlightArmReward& Card = Rewards.AddDefaulted_GetRef();
	Card.Type = EArmReward::Affix;
	Card.Affix = Affix;
	Card.Tier = Tier;
	Card.Name = AffixNames[Index];
	Card.Rarity = RarityNames[Tier];
	Card.BuildTag = SchoolNames[Index];
	switch (Affix)
	{
	case EArmAffix::Precision:
		Card.Description = FString::Printf(TEXT("暴击率 +%.1f 个百分点。"), 7.f * Power);
		break;
	case EArmAffix::Blast:
		Card.Description = FString::Printf(TEXT("全部挂架的基础攻击 +%.1f。"), 1.8f * Power);
		break;
	case EArmAffix::Flux:
		Card.Description = FString::Printf(TEXT("基础射速 +%.2f 轮/秒，全部挂架同步提速。"), .36f * Power);
		break;
	case EArmAffix::Hull:
		Card.Description = FString::Printf(TEXT("耐久上限 +%.0f，装甲 +%.1f。"), 16.f * Power, 1.5f * Power);
		break;
	}
	if (Affix != EArmAffix::Hull)
	{
		const int32 Next = BuildStacks(Affix) + 1;
		Card.Description += FString::Printf(TEXT(" %s %d → %d 层。"), SchoolNames[Index], Next - 1, Next);
		if (Next == 2 || Next == 4)
		{
			const TCHAR* Unlocks[][2] = {
				{TEXT("暴击额外贯穿一架。"), TEXT("暴击伤害提升至 260%。")},
				{TEXT("所有弹药开始造成范围伤害。"), TEXT("爆炸范围与群伤提升。")},
				{TEXT("每三轮齐射追加连锁。"), TEXT("每两轮齐射追加连锁。")}
			};
			Card.Description += Unlocks[Index][Next == 4 ? 1 : 0];
		}
	}
}

void FFlightArmory::OfferRelic(EArmRelic Kind)
{
	FFlightArmReward& Card = Rewards.AddDefaulted_GetRef();
	Card.Type = EArmReward::Relic;
	Card.Relic = Kind;
	const int32 Rank = RelicRank(Kind) + 1;
	Card.Name = RelicNames[static_cast<int32>(Kind)];
	Card.Description = RelicEffect(Kind, Rank);
	Card.Rarity = Rank == 1 ? TEXT("首领遗物") : TEXT("遗物强化");
	Card.BuildTag = FString::Printf(TEXT("模块 Mk.%d"), Rank);
	if (bSortie)
	{
		Card.Rarity = TEXT("本次出击 · 遗物");
		Card.BuildTag = TEXT("整备点");
		if (Kind == EArmRelic::Chamber)
			Card.Description = TEXT("直射弹附带爆区；已有爆区半径扩大 35%。全部弹速降低 12%。");
	}
}

void FFlightArmory::RollProtocols(FRandomStream& Random, int32 Level)
{
	uint32 PreviousHand = 0;
	for (const auto& Old : Rewards)
		if (Old.Type == EArmReward::Protocol) PreviousHand |= 1u << uint32(Old.Protocol);
	Rewards.Reset(3);
	bool bPlasma = false, bArc = false, bSecondary = false;
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		bPlasma |= Slots[Slot].Kind == EArmWeapon::Plasma;
		bArc |= Slots[Slot].Kind == EArmWeapon::Arc;
		bSecondary |= Slot > 0 && Slots[Slot].Kind != EArmWeapon::None;
	}
	const bool bBlast = bPlasma || BuildStacks(EArmAffix::Blast) > 0 || RelicRank(EArmRelic::Chamber) > 0 || HasProtocol(EFlightProtocol::BlastPulse);
	const bool bCanChain = bArc || RelicRank(EArmRelic::Relay) > 0 || BuildStacks(EArmAffix::Flux) > 0;
	TArray<EFlightProtocol, TInlineAllocator<16>> Pool;
	int32 Owned = 0;
	for (int32 I = 0; I < UE_ARRAY_COUNT(Protocols); ++I)
	{
		const auto P = static_cast<EFlightProtocol>(I);
		if (HasProtocol(P)) { ++Owned; continue; }
		if (P == EFlightProtocol::Cluster && !bPlasma) continue;
		if (P == EFlightProtocol::Recharge && !bShieldModule) continue;
		if (P == EFlightProtocol::Shrapnel && !bBlast) continue;
		if (P == EFlightProtocol::Mark && (!bSecondary || !bCanChain)) continue;
		if ((P == EFlightProtocol::ChainReturn || P == EFlightProtocol::Discharge) && !bCanChain) continue;
		Pool.Add(P);
	}
	const bool bMilestone = (Owned + 1) % 5 == 0;
	bool bNewCard = false;
	for (int32 Pick = 0; Pick < 3 && Pool.Num(); ++Pick)
	{
		TArray<int32, TInlineAllocator<64>> Weighted;
		const bool bForceSchool = bMilestone && Pick == 0 && Pool.ContainsByPredicate(
			[&](EFlightProtocol P){ return ProtocolSchool(P) == PrimarySchool; });
		const bool bOfferNew = PreviousHand && !bNewCard && !bForceSchool && Pool.ContainsByPredicate(
			[&](EFlightProtocol P){ return !(PreviousHand & (1u << uint32(P))); });
		for (int32 I = 0; I < Pool.Num(); ++I)
		{
			const EArmAffix School = ProtocolSchool(Pool[I]);
			if (bForceSchool && School != PrimarySchool) continue;
			if (bOfferNew && (PreviousHand & (1u << uint32(Pool[I])))) continue;
			const int32 Weight = 2 + int32(School == PrimarySchool) + int32(School != EArmAffix::Hull && SchoolEquipped(School));
			for (int32 N = 0; N < Weight; ++N) Weighted.Add(I);
		}
		const int32 Index = Weighted[Random.RandRange(0, Weighted.Num() - 1)];
		const EFlightProtocol P = Pool[Index];
		bNewCard |= !(PreviousHand & (1u << uint32(P)));
		Pool.RemoveAtSwap(Index);
		const EArmAffix School = ProtocolSchool(P);
		auto& Card = Rewards.AddDefaulted_GetRef();
		Card.Type = EArmReward::Protocol;
		Card.Protocol = P;
		Card.Affix = School;
		Card.Name = Protocols[int32(P)].Name;
		Card.Description = Protocols[int32(P)].Effect;
		Card.Rarity = TEXT("本次出击 · 协议");
		Card.BuildTag = School == EArmAffix::Hull ? TEXT("通用") :
			FString::Printf(TEXT("%s %d → %d"), SchoolNames[int32(School)], BuildStacks(School), FMath::Min(4, BuildStacks(School) + 1));
	}
}

void FFlightArmory::RollRewards(FRandomStream& Random, int32 Level)
{
	Rewards.Reset(3);
	// Regular specialization picks let a pilot commit to a school even when
	// the intervening levels have offered off-build equipment.
	if (Level > 0 && Level % 5 == 0)
	{
		for (EArmAffix School : {EArmAffix::Precision, EArmAffix::Blast, EArmAffix::Flux})
			OfferAffix(Random, School, Level);
		return;
	}
	TArray<int32, TInlineAllocator<3>> Ranks;
	TArray<int32, TInlineAllocator<3>> Branches;
	int32 Empty = INDEX_NONE;
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		if (Slots[Slot].Kind == EArmWeapon::None)
		{
			if (Empty == INDEX_NONE) Empty = Slot;
		}
		else if (Slots[Slot].Rank == 2) Branches.Add(Slot);
		else if (Slots[Slot].Rank < MaxRank) Ranks.Add(Slot);
	}
	const EArmAffix Affix = static_cast<EArmAffix>(Random.RandRange(0, 3));
	if (!Branches.IsEmpty())
	{
		const int32 Slot = Branches[Random.RandRange(0, Branches.Num() - 1)];
		OfferRank(Slot, EArmPath::Focus);
		OfferRank(Slot, EArmPath::Array);
		if (Empty != INDEX_NONE) OfferInstall(Random, Empty);
		else OfferAffix(Random, Affix, Level);
		return;
	}
	const bool bCanRank = !Ranks.IsEmpty();
	const int32 RankSlot = bCanRank ? Ranks[Random.RandRange(0, Ranks.Num() - 1)] : INDEX_NONE;
	if (Empty != INDEX_NONE)
	{
		OfferInstall(Random, Empty);
		if (bCanRank) OfferRank(RankSlot, EArmPath::None);
	}
	else
	{
		// An installed secondary is always exchangeable. The starter remains a reliable fallback.
		if (bCanRank) OfferRank(RankSlot, EArmPath::None);
		OfferInstall(Random, Random.RandRange(1, SlotCount - 1));
	}
	OfferAffix(Random, Affix, Level);
	if (Rewards.Num() < 3)
	{
		const EArmAffix Other = static_cast<EArmAffix>((static_cast<int32>(Affix) + Random.RandRange(1, 3)) % 4);
		OfferAffix(Random, Other, Level);
	}
}

void FFlightArmory::RollEquipment(FRandomStream& Random, int32 Sector)
{
	Rewards.Reset(3);
	const int32 First = (Random.RandRange(0, 2) + FMath::Max(0, Sector - 1)) % 3;
	const int32 Step = Random.RandRange(1, 2);
	for (int32 I = 0; I < 3; ++I)
	{
		const auto Kind = static_cast<EArmRelic>((First + I * Step) % 3);
		if (!bSortie || RelicRank(Kind) == 0) OfferRelic(Kind);
	}
}

bool FFlightArmory::ApplyReward(int32 Index)
{
	if (!Rewards.IsValidIndex(Index)) return false;
	const FFlightArmReward& Card = Rewards[Index];
	switch (Card.Type)
	{
	case EArmReward::Install:
		if (!IsSlot(Card.Slot) || Card.Weapon == EArmWeapon::None) return false;
		Slots[Card.Slot] = {Card.Weapon, 1, EArmPath::None};
		Volleys[Card.Slot] = 0;
		break;
	case EArmReward::RankUp:
	case EArmReward::Evolve:
	{
		if (!IsSlot(Card.Slot)) return false;
		FFlightGunSlot& Mount = Slots[Card.Slot];
		if (Mount.Kind != Card.Weapon || Mount.Rank < 1 || Mount.Rank >= MaxRank) return false;
		if ((Mount.Rank == 2) != (Card.Path != EArmPath::None)) return false;
		++Mount.Rank;
		if (Card.Path != EArmPath::None) Mount.Path = Card.Path;
		break;
	}
	case EArmReward::Affix:
		++AffixCounts[static_cast<int32>(Card.Affix)];
		AffixPower[static_cast<int32>(Card.Affix)] += TierPower(Card.Tier);
		break;
	case EArmReward::Relic:
		if (bSortie && RelicRank(Card.Relic) != 0) return false;
		++Relics[static_cast<int32>(Card.Relic)];
		break;
	case EArmReward::Protocol:
		if (!bSortie || Card.Protocol >= EFlightProtocol::Count || HasProtocol(Card.Protocol)) return false;
		ProtocolMask |= 1u << uint32(Card.Protocol);
		break;
	}
	UpdateStats();
	Rewards.Reset();
	return true;
}

void FFlightArmory::FillHUD(FThunderHUDState& HUD) const
{
	HUD.Attack = Stats.Attack;
	HUD.FireRate = Stats.FireRate;
	HUD.CritChance = Stats.CritChance;
	HUD.Armor = Stats.Armor;
	HUD.MaxHP = Stats.MaxHP;
	HUD.Weapons.Reset(SlotCount);
	for (int32 I = 0; I < SlotCount; ++I) HUD.Weapons.Add({SlotName(I), Slots[I].Rank});
	HUD.Choices.Reset(Rewards.Num());
	for (const FFlightArmReward& Card : Rewards) HUD.Choices.Add({Card.Name, Card.Description, Card.Rarity, Card.BuildTag});
	HUD.Equipment.Reset();
	HUD.Synergies.Reset();
	HUD.Affixes.Reset();
	if (bSortie)
	{
		for (int32 I = 0; I < UE_ARRAY_COUNT(Protocols); ++I)
			if (HasProtocol(static_cast<EFlightProtocol>(I))) HUD.Affixes.Add({Protocols[I].Name, Protocols[I].Effect});
	}
	for (int32 I = 0; I < UE_ARRAY_COUNT(AffixCounts); ++I)
	{
		if (AffixCounts[I] == 0) continue;
		FString Effect;
		switch (static_cast<EArmAffix>(I))
		{
		case EArmAffix::Precision:
			Effect = FString::Printf(TEXT("暴击率 +%.1f 个百分点"), 100.f * (Stats.CritChance - .08f));
			break;
		case EArmAffix::Blast:
		{
			const float StartingAttack = RelicRank(EArmRelic::Relay) ? 9.f * .88f : 9.f;
			Effect = FString::Printf(TEXT("基础攻击 +%.2f"), Stats.Attack - StartingAttack);
			break;
		}
		case EArmAffix::Flux:
		{
			const float StartingRate = RelicRank(EArmRelic::Echo) ? 3.5f * .92f : 3.5f;
			Effect = FString::Printf(TEXT("射速 +%.2f 轮/秒"), Stats.FireRate - StartingRate);
			break;
		}
		case EArmAffix::Hull:
			Effect = FString::Printf(TEXT("耐久上限 +%.0f，装甲 +%.2f"), Stats.MaxHP - 100.f, Stats.Armor);
			break;
		}
		HUD.Affixes.Add({FString::Printf(TEXT("%s ×%d"), AffixNames[I], AffixCounts[I]), Effect});
	}
	for (int32 I = 0; I < 3; ++I)
	{
		if (Relics[I] > 0)
		{
			const auto Kind = static_cast<EArmRelic>(I);
			const FString Name = bSortie ? FString(RelicNames[I]) : FString::Printf(TEXT("%s Mk.%d"), RelicNames[I], Relics[I]);
			const FString Effect = bSortie && Kind == EArmRelic::Chamber ? TEXT("直射附加爆区或扩大已有爆区 35%，全弹速 -12%。") : RelicEffect(Kind, Relics[I]);
			HUD.Equipment.Add({Name, Effect});
		}
		const EArmAffix School = static_cast<EArmAffix>(I);
		const int32 Stacks = BuildStacks(School);
		const FString Label = Stacks >= 4 ? FString::Printf(TEXT("%s %d 层"), SchoolNames[I], Stacks) :
			FString::Printf(TEXT("%s %d / %d"), SchoolNames[I], Stacks, Stacks >= 2 ? 4 : 2);
		HUD.Synergies.Add({Label, SynergyEffect(School, Stacks)});
	}
}

void FFlightArmory::Serialize(FArchive& Ar)
{
	for (FFlightGunSlot& Slot : Slots)
	{
		Ar << Slot.Kind << Slot.Rank << Slot.Path;
		if (Slot.Kind > EArmWeapon::Plasma || Slot.Path > EArmPath::Array ||
			Slot.Rank < 0 || Slot.Rank > MaxRank || (Slot.Kind == EArmWeapon::None) != (Slot.Rank == 0))
		{ Ar.SetError(); return; }
	}
	Ar << bSortie << bLightFrame << bShieldModule << PrimarySchool << ProtocolMask << VolleySerial;
	if (PrimarySchool > EArmAffix::Hull || (ProtocolMask >> uint32(EFlightProtocol::Count)) != 0)
	{ Ar.SetError(); return; }
	for (auto& Count : AffixCounts) Ar << Count;
	for (auto& Power : AffixPower) Ar << Power;
	for (auto& Rank : Relics) Ar << Rank;
	for (auto& Volley : Volleys) Ar << Volley;
	for (auto& Volley : WeaponVolleys) Ar << Volley;
	Ar << LastWeakVolley << LastShortVolley << WeakHits << ShortHits << SlipVolleys << MarkedId << NextHeatRefund << NextSkillRefund;
	Ar << Stats.Attack << Stats.FireRate << Stats.CritChance << Stats.Armor << Stats.MaxHP;
	int32 OfferCount = Rewards.Num();
	Ar << OfferCount;
	if (Ar.IsError() || OfferCount < 0 || OfferCount > 3 || WeakHits < 0 || WeakHits > 2 ||
		ShortHits < 0 || ShortHits > 2 || SlipVolleys < 0 || SlipVolleys > 2 ||
		!FMath::IsFinite(Stats.MaxHP) || Stats.MaxHP <= 0 || !FMath::IsFinite(Stats.FireRate) || Stats.FireRate <= 0)
	{ Ar.SetError(); return; }
	if (Ar.IsLoading()) Rewards.SetNum(OfferCount);
	auto Label = [&](FString& Value)
	{
		if (Ar.IsError()) return;
		int32 Length = Value.Len();
		Ar << Length;
		if (Ar.IsError() || Length < 0 || Length > 512) { Ar.SetError(); return; }
		if (Ar.IsLoading())
		{
			auto& Chars = Value.GetCharArray();
			Chars.SetNumUninitialized(Length + 1);
			Chars[Length] = 0;
		}
		if (Length > 0) Ar.Serialize(Value.GetCharArray().GetData(), Length * sizeof(TCHAR));
	};
	for (FFlightArmReward& Reward : Rewards)
	{
		Ar << Reward.Slot << Reward.Type << Reward.Weapon << Reward.Path << Reward.Affix << Reward.Relic << Reward.Tier << Reward.Protocol;
		if (Ar.IsError() || Reward.Type > EArmReward::Protocol || Reward.Weapon > EArmWeapon::Plasma ||
			Reward.Path > EArmPath::Array || Reward.Affix > EArmAffix::Hull || Reward.Relic > EArmRelic::Chamber ||
			Reward.Protocol >= EFlightProtocol::Count || Reward.Slot < INDEX_NONE || Reward.Slot >= SlotCount)
		{ Ar.SetError(); return; }
		Label(Reward.Name);
		Label(Reward.Description);
		Label(Reward.Rarity);
		Label(Reward.BuildTag);
	}
}
