#include "FlightCombat.h"
#include "FlightRun.h"

EFlightRole FlightCombat::Role(EFlightFoe Kind, int32 Id)
{
	if (Kind == EFlightFoe::Commander) return EFlightRole::Flagship;
	if (Kind == EFlightFoe::Scout) return Id % 3 == 0 ? EFlightRole::Charger : EFlightRole::Pursuit;
	if (Kind == EFlightFoe::Gunship) return Id % 3 == 1 ? EFlightRole::Repair : EFlightRole::Shield;
	return EFlightRole::Other;
}

bool FlightCombat::CoreExposed(float Age)
{
	return FMath::Fmod(Age, 6.f) >= 3.45f;
}

bool FlightCombat::PulseCrossed(float Age, float Dt, float At)
{
	return Age >= At && Age - Dt < At;
}

int32 FlightCombat::FlagshipVolley(float Age, float Dt, bool bRadarDisabled, const float (&TurretHP)[2])
{
	const float Phase = FMath::Fmod(Age, 6.f);
	if (TurretHP[0] > 0 && PulseCrossed(Phase, Dt, 1.25f)) return 0;
	if (TurretHP[1] > 0 && PulseCrossed(Phase, Dt, 2.45f)) return 1;
	if (!bRadarDisabled && PulseCrossed(Phase, Dt, 3.4f)) return 2;
	return INDEX_NONE;
}

const TCHAR* FlightCombat::FlagshipWarning(float Age, bool bRadarDisabled, const float (&TurretHP)[2])
{
	const float Phase = FMath::Fmod(Age, 6.f);
	if (Phase < 1.25f && TurretHP[0] > 0) return TEXT("左舷炮充能 · 横移避让");
	if (Phase >= 1.25f && Phase < 2.45f && TurretHP[1] > 0) return TEXT("右舷炮充能 · 横移避让");
	if (Phase >= 2.45f && Phase < 3.4f && !bRadarDisabled) return TEXT("雷达锁定 · 规避或释放诱饵");
	if (CoreExposed(Age)) return TEXT("核心暴露 · 集中射击舰身中央");
	return TEXT("核心装甲闭合 · 可拆两侧炮组");
}

const TCHAR* FlightCombat::Callout(EFlightRole Role)
{
	switch (Role)
	{
	case EFlightRole::Pursuit: return TEXT("尖角标记 · 追击机正在逼近");
	case EFlightRole::Charger: return TEXT("箭头标记 · 冲刺机");
	case EFlightRole::Shield: return TEXT("盾形标记 · 重机正面装甲减伤");
	case EFlightRole::Repair: return TEXT("十字标记 · 维修机可连接附近友机");
	default: return TEXT("");
	}
}

TConstArrayView<FVector2D> FlightCombat::Emblem(EFlightRole Role)
{
	static const FVector2D Pursuit[] = {{-1,-.6},{0,.7},{0,.7},{1,-.6}};
	static const FVector2D Charger[] = {{-1,-.6},{0,.7},{0,.7},{1,-.6},{0,.7},{0,-1.2}};
	static const FVector2D Shield[] = {{-1,.8},{1,.8},{1,.8},{.7,-.4},{.7,-.4},{0,-1},{0,-1},{-.7,-.4},{-.7,-.4},{-1,.8}};
	static const FVector2D Repair[] = {{-1,0},{1,0},{0,-1},{0,1}};
	static const FVector2D Core[] = {{-1,0},{0,1},{0,1},{1,0},{1,0},{0,-1},{0,-1},{-1,0}};
	switch (Role)
	{
	case EFlightRole::Pursuit: return Pursuit;
	case EFlightRole::Charger: return Charger;
	case EFlightRole::Shield: return Shield;
	case EFlightRole::Repair: return Repair;
	case EFlightRole::Flagship: return Core;
	default: return {};
	}
}

void FFlightRun::SetFireInput(bool bMainHeld, bool bLeftHeld, bool bRightHeld)
{
	bFireHeld[0] = bMainHeld; bFireHeld[1] = bLeftHeld; bFireHeld[2] = bRightHeld;
}

void FFlightRun::Evade()
{
	if (!bSortie || HUD.Phase != EThunderHUDPhase::Flying || EvadeCooldown > 0) return;
	EvadeCooldown = bVectorEngine ? 2.6f : 3.2f;
	DodgeTime = .34f;
	Invincible = FMath::Max(Invincible, DodgeTime);
	Armory.NotifyDodge();
}

void FFlightRun::ActivateSkill()
{
	if (!bSortie || HUD.Phase != EThunderHUDPhase::Flying || SkillCooldown > 0) return;
	switch (SkillIndex)
	{
	case 0:
		SlideTime = .3f;
		Invincible = FMath::Max(Invincible, .2f);
		Armory.NotifyDodge();
		SkillCooldown = 5.f;
		break;
	case 1:
		DecoyTime = 3.f;
		SkillCooldown = 7.f;
		break;
	case 2:
		Heat = FMath::Max(0.f, Heat - 65.f);
		bOverheated = Heat > 40.f && bOverheated;
		SkillCooldown = 8.f;
		break;
	}
}

float FFlightRun::TurnMultiplier() const
{
	if (!bSortie) return 1.f;
	return (bLightFrame ? 1.18f : 1.f) * (bVectorEngine ? 1.12f : 1.f)
		* (Armory.HasProtocol(EFlightProtocol::LightFrame) ? 1.15f : 1.f);
}

void FFlightRun::EquipShield(bool bEnabled, bool bAtLaunch)
{
	Armory.bShieldModule = bEnabled;
	if (bAtLaunch)
	{
		Shield = bEnabled ? ShieldCapacity : 0.f;
		ShieldDelay = 0.f;
		ShieldRechargeLeft = ShieldRechargePerNode;
	}
}

void FFlightRun::TickCombat(float Dt)
{
	if (!bSortie) return;
	if (Armory.bShieldModule)
	{
		const float Waiting = FMath::Min(Dt, ShieldDelay);
		ShieldDelay -= Waiting;
		if (Armory.HasProtocol(EFlightProtocol::Recharge))
		{
			const float Charge = FMath::Min3(ShieldCapacity - Shield, ShieldRechargeLeft, (Dt - Waiting) * 3.f);
			Shield += Charge;
			ShieldRechargeLeft -= Charge;
		}
	}
	const float Cooling = (bCoolingModule ? 20.f : 15.f)
		* (Armory.HasProtocol(EFlightProtocol::CoolingBypass) ? 1.25f : 1.f);
	if (bOverheated) OverheatSeconds += Dt;
	Heat = FMath::Max(0.f, Heat - Cooling * Dt);
	if (Heat <= FlightCombat::ResumeHeat) bOverheated = false;
	for (float& Time : GunCooldown) Time = FMath::Max(0.f, Time - Dt);
	SkillCooldown = FMath::Max(0.f, SkillCooldown - Dt);
	EvadeCooldown = FMath::Max(0.f, EvadeCooldown - Dt);
	SlideTime = FMath::Max(0.f, SlideTime - Dt);
	DodgeTime = FMath::Max(0.f, DodgeTime - Dt);
	DecoyTime = FMath::Max(0.f, DecoyTime - Dt);
	HUD.ManeuverHint.Reset();
	if (DecoyTime > 0) HUD.ManeuverHint = TEXT("诱饵就位 · 可截断一次齐射");
}

float FlightCombat::MountCooldown(int32 Slot, float BasePeriod)
{
	return Slot == 0 ? BasePeriod : FMath::Max(.8f, BasePeriod * 2.5f);
}

float FlightCombat::VolleyHeat(int32 Slot, EArmWeapon Weapon, float BasePeriod)
{
	if (Slot == 0) return FMath::Min(3.f, 8.f * BasePeriod);
	return Weapon == EArmWeapon::Plasma ? 34.f : Weapon == EArmWeapon::Seeker ? 23.f : 19.f;
}

bool FFlightRun::TrySortieWeapon(int32 Slot, bool bHasLock)
{
	if (!bSortie || !Armory.Slots[Slot].Rank || GunCooldown[Slot] > 0) return false;
	if (!bFireHeld[Slot] && !(Slot == 0 && bAutoMain)) return false;
	const EArmWeapon Weapon = Armory.Slots[Slot].Kind;
	if (Slot > 0 && (bOverheated || (Weapon == EArmWeapon::Seeker && !bHasLock)))
	{
		if (HUD.ManeuverHint.IsEmpty()) HUD.ManeuverHint = bOverheated ? TEXT("副武器过热 · 热量降至40恢复") : TEXT("追踪弹待锁定 · 对准射界内目标");
		return false;
	}
	const float GunPeriod = Armory.Cooldown(Slot);
	GunCooldown[Slot] = FlightCombat::MountCooldown(Slot, GunPeriod);
	Heat = FMath::Min(FlightCombat::MaxHeat, Heat + FlightCombat::VolleyHeat(Slot, Weapon, GunPeriod));
	if (Heat >= FlightCombat::MaxHeat) bOverheated = true;
	return true;
}

float FFlightRun::ResolveArmor(float Damage, EFlightFoe Kind, int32 Id, float Age, double Facing)
{
	if (!bSortie) return Damage;
	const EFlightRole Role = FlightCombat::Role(Kind, Id);
	if (Role == EFlightRole::Flagship && FlightCombat::CoreExposed(Age))
	{
		++WeakHits;
		return Damage * 1.65f;
	}
	if (Role == EFlightRole::Flagship || (Role == EFlightRole::Shield && Facing > .55))
	{
		++ArmorHits;
		return Damage * .55f;
	}
	return Damage;
}

void FlightCombat::SerializeShot(FArchive& Ar, FFlightShotSpec& S)
{
	Ar << S.Kind << S.Offset << S.Yaw << S.Speed << S.Damage << S.Life << S.bCritical << S.TurnRate
		<< S.Pierce << S.Chain << S.ChainRange << S.ChainScale << S.SplashRadius << S.SplashScale << S.VolleyId;
}

void FFlightRun::SerializeCombat(FArchive& Ar)
{
	Ar << Player << Bank << Invincible << WaveTime << FlightTime << bFocus << NextId
		<< bAutoMain << bOverheated << bLightFrame << bVectorEngine << bCoolingModule << bStabilityModule << bLockModule
		<< SkillIndex << ArmorHits << WeakHits << Heat << SkillCooldown << EvadeCooldown << OverheatSeconds
		<< DodgeTime << SlideTime << DecoyTime << SlideSign;
	Ar << Shield << ShieldDelay << ShieldRechargeLeft;
	if (!(Shield >= 0.f && Shield <= ShieldCapacity && ShieldDelay >= 0.f && ShieldDelay <= 6.f &&
		ShieldRechargeLeft >= 0.f && ShieldRechargeLeft <= ShieldRechargePerNode))
	{ Ar.SetError(); return; }
	for (float& Time : GunCooldown) Ar << Time;
	for (float& Health : TurretHP) Ar << Health;
	for (float& Time : WeaponTimers) Ar << Time;
	// Held keys and one-shot audio belong to the live controller, not a checkpoint.
	if (Ar.IsLoading()) { SetFireInput(false, false, false); Cues.Reset(); }
	using namespace FlightCombat;
	SerializeList(Ar, Enemies, 256, [&](FFlightEnemy& E)
	{
		Ar << E.Id << E.Kind << E.Pos << E.Lane << E.HP << E.MaxHP << E.Age << E.FireIn << E.Pattern << E.bElite;
	});
	SerializeList(Ar, Shots, 8192, [&](FFlightProjectile& S)
	{
		Ar << S.Kind << S.Pos << S.Velocity << S.Damage << S.Life << S.bCritical;
		SerializeShot(Ar, S.Spec);
		SerializeList(Ar, S.HitIds, 256, [&](int32& Id) { Ar << Id; });
	});
	SerializeList(Ar, Sparks, 8192, [&](FFlightSpark& S) { Ar << S.Pos << S.Velocity << S.Life << S.MaxLife << S.bFriendly; });
	SerializeList(Ar, Impacts, 4096, [&](FFlightImpact& I) { Ar << I.Start << I.End << I.Radius << I.Life; });
}
