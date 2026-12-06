#include "FlightRun.h"

namespace
{
struct FSector
{
	const TCHAR* Name;
	const TCHAR* Boss;
	float BossHP;
};

constexpr FSector Route[] = {
	{TEXT("裂潮群岛"), TEXT("鸢尾巡防舰"), 350},
	{TEXT("赤礁航道"), TEXT("赤鲨重装机"), 630},
	{TEXT("雾松海峡"), TEXT("蜂后指挥机"), 1030},
	{TEXT("暮光防线"), TEXT("风暴旗舰"), 1640}
};
}

void FFlightRun::Reset(int32 Seed)
{
	*this = FFlightRun();
	Dice.Initialize(Seed);
	Armory.Reset();
	Armory.FillHUD(HUD);
	HUD.HP = HUD.MaxHP;
	HUD.NextXP = 8;
	HUD.SectorCount = UE_ARRAY_COUNT(Route);
	HUD.WaveCount = 3;
	HUD.SectorName = Route[0].Name;
}

void FFlightRun::Launch(EThunderFlightMode Mode)
{
	if (HUD.Phase != EThunderHUDPhase::Briefing) return;
	HUD.Mode = Mode;
	HUD.Phase = EThunderHUDPhase::Flying;
	BeginWave(1, 1);
}

void FFlightRun::BeginWave(int32 Sector, int32 Wave)
{
	HUD.Sector = Sector;
	HUD.Wave = Wave;
	HUD.SectorName = Route[Sector - 1].Name;
	HUD.BossName = Route[Sector - 1].Boss;
	HUD.BossHP = HUD.BossMaxHP = 0;
	WaveTime = 0;
	GroupsSent = 0;
	TargetGroups = Wave == 3 ? 6 : 8 + Sector / 2;
	bBossSpawned = false;
	SpawnIn = .45f;
	// Adjacent waves always use different flight paths. Later runs vary their order.
	const int32 Previous = static_cast<int32>(Formation);
	Formation = Sector == 1 && Wave == 1 ? EFormation::Column :
		static_cast<EFormation>((Previous + Dice.RandRange(1, 3)) % 4);
	const TCHAR* Names[] = {TEXT("拦截纵队"), TEXT("双翼夹击"), TEXT("扫荡中队"), TEXT("精英截击")};
	HUD.EncounterName = Wave == 3 ? TEXT("突破旗舰护航群") : Names[static_cast<int32>(Formation)];
}

float FFlightRun::EnemyHealth(EFlightFoe Kind, bool bElite) const
{
	if (Kind == EFlightFoe::Commander) return Route[HUD.Sector - 1].BossHP;
	if (Kind == EFlightFoe::Objective)
		return (SortieNode == EFlightNode::Elite ? 138.f : SortieNode == EFlightNode::Relay ? 85.f : 40.f) * (1.f + .25f * (HUD.Sector - 1));
	const float Hull = Kind == EFlightFoe::Scout ? 14.f + 5 * HUD.Sector : 33.f + 15 * HUD.Sector;
	return Hull * (bElite ? 2.1f : 1.f);
}

void FFlightRun::TickCampaign(float Dt, int32 ActiveEnemies, TFunctionRef<void(EFlightFoe, float, bool)> Spawn)
{
	if (HUD.Phase != EThunderHUDPhase::Flying) return;
	if (HUD.XP >= HUD.NextXP)
	{
		HUD.XP -= HUD.NextXP;
		if (bSortie)
		{
			HUD.NextXP += 40;
			OfferProtocol(false);
			return;
		}
		++HUD.Level;
		HUD.NextXP += 8;
		Armory.RollRewards(Dice, HUD.Level);
		Armory.FillHUD(HUD);
		HUD.Phase = EThunderHUDPhase::Upgrade;
		Cues.AddUnique(EFlightCue::Upgrade);
		return;
	}
	FlightTime += Dt;
	WaveTime += Dt;
	Invincible = FMath::Max(0.f, Invincible - Dt);
	HUD.CritTime = FMath::Max(0.f, HUD.CritTime - Dt);
	HUD.ComboTime = FMath::Max(0.f, HUD.ComboTime - Dt);
	if (HUD.ComboTime <= 0) HUD.Combo = 0;
	SpawnIn -= Dt;
	if (bSortie)
	{
		TickSortie(ActiveEnemies, Spawn);
		return;
	}
	if (GroupsSent == TargetGroups)
	{
		if (HUD.Wave < HUD.WaveCount)
		{
			if (ActiveEnemies == 0)
			{
				HUD.HP = FMath::Min(HUD.MaxHP, HUD.HP + 10);
				BeginWave(HUD.Sector, HUD.Wave + 1);
			}
		}
		else if (!bBossSpawned && (ActiveEnemies <= 3 || SpawnIn < -3))
		{
			bBossSpawned = true;
			Spawn(EFlightFoe::Commander, 0, false);
			HUD.BossMaxHP = HUD.BossHP = EnemyHealth(EFlightFoe::Commander, false);
			HUD.EncounterName = TEXT("击落守关旗舰");
		}
		return;
	}
	if (SpawnIn > 0 || ActiveEnemies >= 10) return;

	const float Center = GroupsSent == 0 ? 0.f : Dice.FRandRange(-410.f, 410.f);
	const int32 Count = GroupsSent == 0 && HUD.Sector == 1 ? 1 : 2 + (GroupsSent + HUD.Sector) % 3;
	for (int32 I = 0; I < Count; ++I)
	{
		const float Offset = (I - (Count - 1) * .5f) * 150;
		float Lane = Center + Offset;
		if (Formation == EFormation::Pincer) Lane = (I % 2 ? 1 : -1) * (370.f + 80 * I);
		if (Formation == EFormation::Sweep) Lane = FMath::Sin((GroupsSent + I * .34f) * .92f) * 570;
		const bool bElite = I == Count / 2 && (GroupsSent + 1) % (Formation == EFormation::Intercept ? 3 : 6) == 0;
		const bool bGunship = bElite || (GroupsSent + I + HUD.Sector) % 5 == 0;
		Spawn(bGunship ? EFlightFoe::Gunship : EFlightFoe::Scout, Lane, bElite);
	}
	++GroupsSent;
	SpawnIn = Dice.FRandRange(3.05f, 3.6f) - HUD.Sector * .08f;
}

void FFlightRun::AwardKill(EFlightFoe Kind, bool bElite)
{
	if (HUD.Phase != EThunderHUDPhase::Flying) return;
	const bool bBoss = Kind == EFlightFoe::Commander;
	const int32 XP = bBoss ? 25 : (Kind == EFlightFoe::Gunship ? 7 : 4) * (bElite ? 2 : 1);
	++HUD.Kills;
	++HUD.Combo;
	HUD.BestCombo = FMath::Max(HUD.BestCombo, HUD.Combo);
	HUD.ComboTime = 3.4f;
	HUD.XP += XP;
	HUD.Score += FMath::RoundToInt(XP * 25 * HUD.Sector * (1.f + .05f * FMath::Min(10, HUD.Combo - 1)));
	Cues.AddUnique(EFlightCue::Burst);
	if (bSortie && Kind == EFlightFoe::Objective)
	{
		bObjectiveDown = true;
		// The pickup is recorded on impact, even if the pilot is lost later in this simulation step.
		if (SortieNode == EFlightNode::Salvage) RecoveredWeapon = SalvageWeapon;
		else if (SortieNode == EFlightNode::Elite)
		{
			RecoveredWeapon = EArmWeapon::Arc;
			RecoveredSkill = 1;
		}
		return;
	}
	if (!bBoss) return;
	HUD.BossHP = 0;
	if (bSortie)
	{
		if (SortieNode != EFlightNode::Flagship || !bBossSpawned) return;
		PendingParts += 20 + 5 * HUD.Sector;
		RecoveredWeapon = EArmWeapon::Lance;
		RecoveredSkill = 2;
		SettledParts = PendingParts;
		LastNodeReport = FString::Printf(TEXT("%s已击破。缴获离子长矛与主动排热技能。"), *HUD.BossName);
		HUD.Phase = EThunderHUDPhase::Victory;
		Cues.AddUnique(EFlightCue::Victory);
		return;
	}
	if (HUD.Sector == HUD.SectorCount)
	{
		HUD.Phase = EThunderHUDPhase::Victory;
		Cues.AddUnique(EFlightCue::Victory);
		return;
	}
	Armory.RollEquipment(Dice, HUD.Sector);
	Armory.FillHUD(HUD);
	HUD.Phase = EThunderHUDPhase::Loadout;
	Cues.AddUnique(EFlightCue::Upgrade);
}

void FFlightRun::SelectUpgrade(int32 Index)
{
	const bool bRefit = HUD.Phase == EThunderHUDPhase::Loadout;
	const bool bService = bSortie && HUD.Phase == EThunderHUDPhase::Service;
	if (!bRefit && !bService && HUD.Phase != EThunderHUDPhase::Upgrade) return;
	const float OldMaxHP = HUD.MaxHP;
	const bool bHadRecon = bSortie && Armory.HasProtocol(EFlightProtocol::Recon);
	if (!Armory.ApplyReward(Index)) return;
	Armory.FillHUD(HUD);
	HUD.HP = bSortie ? HUD.MaxHP * FMath::Clamp(HUD.HP / FMath::Max(1.f, OldMaxHP), 0.f, 1.f) :
		FMath::Min(HUD.MaxHP, HUD.HP + FMath::Max(0.f, HUD.MaxHP - OldMaxHP));
	HUD.Choices.Reset();
	HUD.Phase = EThunderHUDPhase::Flying;
	if (bSortie)
	{
		if (!bHadRecon && Armory.HasProtocol(EFlightProtocol::Recon)) ++ProtocolRerolls;
		if (bService) OpenRouteChoice(true);
		else if (bNodeProtocol) AdvanceAfterProtocol();
		return;
	}
	if (bRefit)
	{
		Enemies.Reset();
		Shots.Reset();
		Impacts.Reset();
		Sparks.Reset();
		HUD.HP = FMath::Min(HUD.MaxHP, HUD.HP + HUD.MaxHP * .35f);
		Invincible = 1.5f;
		HUD.ComboTime = 0;
		BeginWave(HUD.Sector + 1, 1);
	}
}

void FFlightRun::RecordCritical(float Damage)
{
	HUD.LastCritDamage = FMath::RoundToInt(Damage);
	HUD.CritTime = .66f;
}

void FFlightRun::TakeHit(float Damage)
{
	if (Invincible > 0 || HUD.Phase != EThunderHUDPhase::Flying) return;
	if (bSortie)
	{
		ShieldDelay = 6.f;
		const float Blocked = Armory.bShieldModule ? FMath::Min(Shield, FMath::Max(0.f, Damage)) : 0.f;
		Shield -= Blocked;
		const float Remaining = FMath::Max(0.f, Damage - Blocked);
		HUD.HP = FMath::Max(0.f, HUD.HP - FMath::Min(Remaining, FMath::Max(2.f, Remaining - HUD.Armor)));
	}
	else HUD.HP = FMath::Max(0.f, HUD.HP - FMath::Max(2.f, Damage - HUD.Armor));
	Invincible = 1.05f;
	if (HUD.Mode == EThunderFlightMode::Classic) Explosion(Player, 14, true);
	Cues.AddUnique(EFlightCue::Damage);
	if (HUD.HP <= 0)
	{
		if (bSortie) SettledParts = PendingParts / 2;
		HUD.Phase = EThunderHUDPhase::Defeat;
	}
}

const TCHAR* FFlightRun::SectorTitle(int32 Sector)
{
	return Route[FMath::Clamp(Sector, 1, int32(UE_ARRAY_COUNT(Route))) - 1].Name;
}

void FFlightRun::LaunchSortie(EThunderFlightMode Mode, int32 Sector)
{
	if (HUD.Phase != EThunderHUDPhase::Briefing) return;
	bSortie = true;
	HUD.Mode = Mode;
	HUD.Sector = FMath::Clamp(Sector, 1, int32(UE_ARRAY_COUNT(Route)));
	HUD.SectorName = SectorTitle(HUD.Sector);
	HUD.BossName = Route[HUD.Sector - 1].Boss;
	HUD.NextXP = 42;
	HUD.WaveCount = 5;
	bSwapSupply = Dice.RandRange(0, 1) != 0;
	bSwapThreat = Dice.RandRange(0, 1) != 0;
	SalvageWeapon = (HUD.Sector == 1 || Dice.RandRange(0, 1) == 0) ? EArmWeapon::Plasma : EArmWeapon::Arc;
	BeginNode(EFlightNode::Patrol, 1);
}
