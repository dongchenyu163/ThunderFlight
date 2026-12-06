#include "FlightRun.h"
#include "FlightCombat.h"
#include "FlightCover.h"

namespace
{
constexpr float PlayerRadius = 16;

double SegmentDistanceSq(FVector2D Start, FVector2D End, FVector2D Point)
{
	const FVector2D Delta = End - Start;
	const double T = FMath::Clamp(FVector2D::DotProduct(Point - Start, Delta) / FMath::Max(Delta.SizeSquared(), .0001), 0., 1.);
	return (Point - Start - T * Delta).SizeSquared();
}

EFlightShot ShotKind(EArmWeapon Weapon)
{
	switch (Weapon)
	{
	case EArmWeapon::Fan: return EFlightShot::Fan;
	case EArmWeapon::Seeker: return EFlightShot::Seeker;
	case EArmWeapon::Lance: return EFlightShot::Lance;
	case EArmWeapon::Arc: return EFlightShot::Arc;
	case EArmWeapon::Plasma: return EFlightShot::Plasma;
	default: return EFlightShot::Pulse;
	}
}
}

float FFlightEnemy::Radius() const
{
	return Kind == EFlightFoe::Commander ? 93.f : bElite ? 58.f : Kind == EFlightFoe::Gunship ? 48.f : 36.f;
}

double FFlightRun::CoverEntry(FVector2D Start, FVector2D End) const
{
	return HasIslandCover() ? FlightCover::ClassicEntry(Start, End) : 2.;
}

void FFlightRun::SpawnEnemy(EFlightFoe Kind, float Lane, bool bElite)
{
	auto& Foe = Enemies.AddDefaulted_GetRef();
	Foe.Id = NextId++;
	Foe.Kind = Kind;
	Foe.bElite = bElite;
	Foe.Lane = FMath::Clamp(Lane, -750.f, 750.f);
	Foe.Pos = {735, Foe.Lane};
	Foe.MaxHP = Foe.HP = EnemyHealth(Kind, bElite);
	Foe.FireIn = Kind == EFlightFoe::Commander ? 1.7f : Dice.FRandRange(1.6f, 2.7f);
}

void FFlightRun::FireHostile(FFlightEnemy& Foe)
{
	FVector2D Origin = Foe.Pos - FVector2D(Foe.Radius(), 0);
	if (bSortie && Foe.Kind == EFlightFoe::Commander && Foe.Pattern < 2)
		Origin.Y += Foe.Pattern == 0 ? -64 : 64;
	const FVector2D Aim = (Player - Origin).GetSafeNormal();
	auto Emit = [&](FVector2D Dir, float Speed)
	{
		Shots.Add({EFlightShot::Hostile, Origin, Dir * Speed, 9.f + HUD.Sector, 8.f});
	};
	if (bSortie && Foe.Kind == EFlightFoe::Commander)
	{
		if (Foe.Pattern == 2)
		{
			if (CoverEntry(Origin, Player) <= 1.) return;
			if (DecoyTime > 0) { DecoyTime = 0; return; }
			for (int32 I = -1; I <= 1; ++I) Emit(Aim.GetRotated(I * 11), 280);
		}
		else for (int32 I = -2; I <= 2; ++I) Emit(Aim.GetRotated(I * 16), 235);
		return;
	}
	if (Foe.Kind != EFlightFoe::Commander)
	{
		if (bSortie && DecoyTime > 0 && Foe.Kind == EFlightFoe::Scout) { DecoyTime = 0; return; }
		const int32 Half = Foe.bElite || Foe.Kind == EFlightFoe::Gunship ? 1 : 0;
		for (int32 I = -Half; I <= Half; ++I) Emit(Aim.GetRotated(I * 16), Foe.bElite ? 255 : 215);
		return;
	}
	const int32 Beat = Foe.Pattern++;
	const bool bEnraged = Foe.HP < Foe.MaxHP * .5f;
	const int32 Style = (HUD.Sector - 1 + Beat % 2) % 4;
	const FVector2D Forward(-1, 0);
	switch (Style)
	{
	case 0: // A sweeping fan with a moving central corridor.
		for (int32 I = -4; I <= 4; ++I)
			if (I != Beat % 5 - 2) Emit(Forward.GetRotated(I * 14 + 9 * FMath::Sin(Foe.Age)), bEnraged ? 265 : 215);
		break;
	case 1: // Two staggered speeds along the same aimed lanes.
		for (int32 I = -1; I <= 1; ++I) { Emit(Aim.GetRotated(I * 15), 235); Emit(Aim.GetRotated(I * 15), 315); }
		break;
	case 2: // A rotating wheel leaves broad gaps between its spokes.
		for (int32 I = 0; I < 12; ++I) Emit(Forward.GetRotated(I * 30 + Beat * 13), bEnraged ? 260 : 198);
		break;
	default:
		for (int32 I = -3; I <= 3; ++I) Emit(Forward.GetRotated(I * 17 + (Beat % 2 ? 12 : -12)), 208 + FMath::Abs(I) * 28);
		break;
	}
}

void FFlightRun::UpdateEnemies(float Dt)
{
	for (int32 I = Enemies.Num() - 1; I >= 0; --I)
	{
		auto& Foe = Enemies[I];
		Foe.Age += Dt;
		const EFlightRole Role = bSortie ? FlightCombat::Role(Foe.Kind, Foe.Id) : EFlightRole::Other;
		if (Foe.Kind == EFlightFoe::Commander)
		{
			const float Hover = 308 + 45 * FMath::Sin(Foe.Age * .72f);
			Foe.Pos.X = FMath::Max(double(Hover), Foe.Pos.X - Dt * 160);
			Foe.Pos.Y = 415 * FMath::Sin(Foe.Age * (.35f + .035f * HUD.Sector));
			HUD.BossHP = Foe.HP;
			if (bSortie)
			{
				HUD.ManeuverHint = FlightCombat::FlagshipWarning(Foe.Age, bSupportDisabled, TurretHP);
				Foe.Pattern = FlightCombat::FlagshipVolley(Foe.Age, Dt, bSupportDisabled, TurretHP);
				if (Foe.Pattern != INDEX_NONE) FireHostile(Foe);
			}
		}
		else if (Foe.Kind == EFlightFoe::Objective)
		{
			Foe.Pos.X = FMath::Max(275., Foe.Pos.X - Dt * 170.f);
			if (SortieNode == EFlightNode::Transport)
				Foe.Pos.Y = Foe.Lane + 390.f * FMath::Sin(Foe.Age * .18f);
			else if (SortieNode == EFlightNode::Elite)
				Foe.Pos.Y = Foe.Lane + 400.f * FMath::Sin(Foe.Age * .57f);
		}
		else
		{
			const bool Heavy = Foe.Kind == EFlightFoe::Gunship;
			const bool bCharge = Role == EFlightRole::Charger && Foe.Age >= 2.1f && Foe.Age < 3.45f;
			const bool bWindup = Role == EFlightRole::Charger && Foe.Age >= 1.15f && Foe.Age < 2.1f;
			Foe.Pos.X -= Dt * (bWindup ? 32.f : bCharge ? 565.f : Heavy ? 100.f : 148.f);
			const float Drift = FMath::Sin(Foe.Age * (Heavy ? .86f : 1.5f) + Foe.Id * .36f);
			if (Role == EFlightRole::Charger)
			{
				if (Foe.Age < 1.15f) Foe.Pos.Y = FMath::FInterpConstantTo(Foe.Pos.Y, Player.Y, double(Dt), 220.);
				if (bWindup && HUD.BossHP <= 0) HUD.ManeuverHint = TEXT("冲刺预警 · 移出箭头航道");
			}
			else if (Role == EFlightRole::Pursuit)
				Foe.Pos.Y = FMath::FInterpConstantTo(Foe.Pos.Y, Player.Y + 115 * FMath::Sin(Foe.Age + Foe.Id), double(Dt), 116.);
			else if (Formation == EFormation::Pincer)
				Foe.Pos.Y = Foe.Lane * FMath::Cos(Foe.Age * .35f);
			else if (Formation == EFormation::Intercept && Foe.bElite && Foe.Age < 5)
				Foe.Pos.Y = FMath::FInterpConstantTo(double(Foe.Pos.Y), Player.Y, double(Dt), 100.);
			else Foe.Pos.Y = Foe.Lane + (Formation == EFormation::Sweep ? 190 : 85) * Drift;
			if (Role == EFlightRole::Repair && (FlightCombat::PulseCrossed(Foe.Age, Dt, 2.3f)
				|| FlightCombat::PulseCrossed(Foe.Age, Dt, 4.6f) || FlightCombat::PulseCrossed(Foe.Age, Dt, 6.9f)))
			{
				FFlightEnemy* Recipient = nullptr;
				for (auto& Ally : Enemies)
					if (Ally.Id != Foe.Id && Ally.HP < Ally.MaxHP && Ally.Kind != EFlightFoe::Objective
						&& FVector2D::DistSquared(Ally.Pos, Foe.Pos) < FMath::Square(390.f)
						&& CoverEntry(Foe.Pos, Ally.Pos) > 1.
						&& (!Recipient || Ally.HP / Ally.MaxHP < Recipient->HP / Recipient->MaxHP))
						Recipient = &Ally;
				if (Recipient)
				{
					Recipient->HP = FMath::Min(Recipient->MaxHP, Recipient->HP + 10.f);
					Impacts.Add({Foe.Pos, Recipient->Pos, 0, .6f});
				}
			}
		}
		if (HasIslandCover())
		{
			// Keep longitudinal movement free so patrols can always exit after deflecting sideways.
			for (int32 Rock = 0; Rock < FlightCover::Count; ++Rock)
			{
				const auto Pillar = FlightCover::Classic(Rock);
				const FVector2D Offset = Foe.Pos - Pillar.Center;
				const double R = Pillar.Radius + Foe.Radius() * .55f;
				if (Offset.SizeSquared() < R * R)
					Foe.Pos.Y = Pillar.Center.Y + (Offset.Y < 0 ? -1. : 1.) * FMath::Sqrt(R * R - Offset.X * Offset.X);
			}
		}
		Foe.FireIn -= Dt;
		if (Role != EFlightRole::Flagship && Role != EFlightRole::Repair && Role != EFlightRole::Charger
			&& Foe.FireIn <= 0 && Foe.Pos.X > -380 && Foe.Pos.X < 515 && (Foe.Kind != EFlightFoe::Objective || Foe.bElite))
		{
			FireHostile(Foe);
			Foe.FireIn = Foe.Kind == EFlightFoe::Commander ? (Foe.HP < Foe.MaxHP * .5f ? .82f : 1.22f) :
				Foe.bElite ? 1.62f : Dice.FRandRange(2.4f, 3.8f);
		}
		if ((Player - Foe.Pos).SizeSquared() < FMath::Square(Foe.Radius() + PlayerRadius)) TakeHit(18);
		if (Foe.Pos.X < -790) Enemies.RemoveAtSwap(I);
	}
}

void FFlightRun::FireWeapon(int32 Slot)
{
	TArray<FFlightShotSpec> Volley;
	Armory.MakeVolley(Slot, Dice, Volley);
	for (auto S : Volley)
	{
		if (bSortie && bStabilityModule) S.Yaw *= FlightCombat::StabilizedSpread;
		if (bSortie && bLockModule) S.TurnRate *= 1.35f;
		FFlightProjectile Shot{ShotKind(S.Kind), Player + FVector2D(49, S.Offset), FVector2D(S.Speed, 0).GetRotated(S.Yaw), S.Damage, S.Life, S.bCritical};
		Shot.Spec = S;
		Shots.Add(MoveTemp(Shot));
	}
	if (Slot == 0) Cues.AddUnique(EFlightCue::Fire);
}

void FFlightRun::Explosion(FVector2D Pos, int32 Count, bool bFriendly)
{
	for (int32 I = 0; I < Count; ++I)
	{
		const float Life = Dice.FRandRange(.16f, .44f);
		Sparks.Add({Pos, FVector2D(Dice.FRandRange(60, 260), 0).GetRotated(Dice.FRandRange(0, 360)), Life, Life, bFriendly});
	}
}

void FFlightRun::HitTarget(int32 Id, float Damage)
{
	const int32 I = Enemies.IndexOfByPredicate([Id](const FFlightEnemy& E){ return E.Id == Id; });
	if (I == INDEX_NONE || HUD.Phase != EThunderHUDPhase::Flying) return;
	auto& Foe = Enemies[I];
	const double Facing = FVector2D::DotProduct((Player - Foe.Pos).GetSafeNormal(), FVector2D(-1, 0));
	Foe.HP -= ResolveArmor(Damage, Foe.Kind, Foe.Id, Foe.Age, Facing);
	if (Foe.Kind == EFlightFoe::Commander) HUD.BossHP = FMath::Max(0.f, Foe.HP);
	if (Foe.HP > 0) return;
	Explosion(Foe.Pos, Foe.Kind == EFlightFoe::Commander ? 40 : 12, false);
	AwardKill(Foe.Kind, Foe.bElite);
	Enemies.RemoveAtSwap(I);
}

void FFlightRun::ResolveImpact(FFlightProjectile& Shot, FFlightEnemy& Target)
{
	// Copy contact data first; damage may remove and swap an enemy in the array.
	FVector2D Origin = Target.Pos;
	const int32 DirectId = Target.Id;
	Shot.HitIds.Add(DirectId);
	const float Range = FVector2D::Distance(Player, Origin);
	const bool bBoss = Target.Kind == EFlightFoe::Commander;
	const double Side = Shot.Pos.Y - Target.Pos.Y;
	const int32 Turret = Side < 0 ? 0 : 1;
	const bool bTurret = bSortie && bBoss && FMath::Abs(Side) >= 40. && TurretHP[Turret] > 0;
	const bool bExposed = bBoss && !bTurret && FlightCombat::CoreExposed(Target.Age);
	const bool bArmored = (bBoss && !bExposed) || (FlightCombat::Role(Target.Kind, DirectId) == EFlightRole::Shield
		&& (Player - Origin).GetSafeNormal().X < -.55);
	const float Direct = Armory.DirectHit(Shot.Spec, Shot.Damage, Range, DirectId, bExposed, bArmored, bBoss, Target.FireIn);
	if (Shot.bCritical) RecordCritical(Direct);
	Explosion(Origin, Shot.bCritical ? 7 : 3, false);
	Cues.AddUnique(EFlightCue::Hit);
	const int32 PreviousKills = HUD.Kills;
	if (bTurret)
	{
		TurretHP[Turret] = FMath::Max(0.f, TurretHP[Turret] - Direct);
		if (TurretHP[Turret] == 0) Explosion(Origin + FVector2D(0, Side), 15, false);
	}
	else HitTarget(DirectId, Direct);
	if (HUD.Kills > PreviousKills) Armory.OnDirectKill(Shot.Spec, Range, FlightTime, Heat);
	if (Shot.Spec.SplashRadius > 0)
	{
		Impacts.Add({Origin, Origin, Shot.Spec.SplashRadius, .22f});
		TArray<int32, TInlineAllocator<12>> Nearby;
		for (const auto& E : Enemies)
			if (!Shot.HitIds.Contains(E.Id) && (E.Pos - Origin).SizeSquared() <= FMath::Square(Shot.Spec.SplashRadius))
				Nearby.Add(E.Id);
		for (int32 Id : Nearby)
		{
			Shot.HitIds.Add(Id);
			HitTarget(Id, Shot.Damage * Shot.Spec.SplashScale);
		}
	}
	int32 Hops = 0;
	const double MaxRangeSq = FMath::Square(Shot.Spec.ChainRange);
	for (; Hops < Shot.Spec.Chain; ++Hops)
	{
		const FFlightEnemy* Next = nullptr;
		double Closest = MaxRangeSq;
		for (const auto& E : Enemies)
		{
			const double D = (E.Pos - Origin).SizeSquared();
			if (Shot.HitIds.Contains(E.Id) || D > MaxRangeSq || CoverEntry(Origin, E.Pos) <= 1.) continue;
			if (Armory.IsMarked(E.Id)) { Next = &E; break; }
			if (D <= Closest) { Closest = D; Next = &E; }
		}
		if (!Next || HUD.Phase != EThunderHUDPhase::Flying) break;
		const int32 NextIdToHit = Next->Id;
		Shot.HitIds.Add(NextIdToHit);
		Impacts.Add({Origin, Next->Pos, 0, .22f});
		Origin = Next->Pos;
		HitTarget(NextIdToHit, Shot.Damage * Shot.Spec.ChainScale);
	}
	if (Shot.Spec.VolleyId && Hops == 0 && Shot.Spec.Chain > 0 && Armory.HasProtocol(EFlightProtocol::Discharge))
		HitTarget(DirectId, Shot.Damage * .25f);
	Armory.OnChainEnd(Shot.Spec, Hops, FlightTime, SkillCooldown);
}

void FFlightRun::UpdateShots(float Dt)
{
	for (int32 I = Shots.Num() - 1; I >= 0; --I)
	{
		auto& Shot = Shots[I];
		const FVector2D Start = Shot.Pos;
		if (Shot.Spec.TurnRate > 0)
		{
			const FFlightEnemy* Closest = nullptr;
			double Distance = TNumericLimits<double>::Max();
			for (const auto& Foe : Enemies)
			{
				const double D = (Foe.Pos - Start).SizeSquared();
				if (D < Distance && !Shot.HitIds.Contains(Foe.Id) && CoverEntry(Start, Foe.Pos) > 1.) { Closest = &Foe; Distance = D; }
			}
			if (Closest)
			{
				const FVector2D Aim = Closest->Pos - Start;
				const float Turn = FMath::RadiansToDegrees(FMath::FindDeltaAngleRadians(FMath::Atan2(Shot.Velocity.Y, Shot.Velocity.X), FMath::Atan2(Aim.Y, Aim.X)));
				Shot.Velocity = Shot.Velocity.GetRotated(FMath::Clamp(Turn, -Shot.Spec.TurnRate * Dt, Shot.Spec.TurnRate * Dt));
			}
		}
		Shot.Pos += Shot.Velocity * Dt;
		const double Obstruction = CoverEntry(Start, Shot.Pos);
		if (Obstruction <= 1.) Shot.Pos = FMath::Lerp(Start, Shot.Pos, Obstruction);
		Shot.Life -= Dt;
		bool Remove = Shot.Life <= 0 || FMath::Abs(Shot.Pos.X) > 820 || FMath::Abs(Shot.Pos.Y) > 1240;
		if (Shot.Kind == EFlightShot::Hostile)
		{
			if (SegmentDistanceSq(Start, Shot.Pos, Player) <= FMath::Square(PlayerRadius + 6))
			{
				TakeHit(Shot.Damage);
				Remove = true;
			}
		}
		else
		{
			// Re-find after each hit. A pierced or chained target may have despawned.
			while (!Remove && HUD.Phase == EThunderHUDPhase::Flying)
			{
				FFlightEnemy* Target = nullptr;
				double Nearest = TNumericLimits<double>::Max();
				for (auto& E : Enemies)
				{
					const double Distance = (E.Pos - Start).SizeSquared();
					if (Distance < Nearest && !Shot.HitIds.Contains(E.Id) &&
						SegmentDistanceSq(Start, Shot.Pos, E.Pos) <= FMath::Square(E.Radius() + 4))
					{ Target = &E; Nearest = Distance; }
				}
				if (!Target) break;
				ResolveImpact(Shot, *Target);
				if (Shot.Spec.Pierce > 0) --Shot.Spec.Pierce;
				else Remove = true;
			}
		}
		if (Remove || Obstruction <= 1.) Shots.RemoveAtSwap(I);
		if (HUD.Phase != EThunderHUDPhase::Flying) break;
	}
}

void FFlightRun::Step(float Dt, FVector2D Movement, bool bPrecision)
{
	if (HUD.Phase != EThunderHUDPhase::Flying) return;
	TickCampaign(Dt, Enemies.Num(), [this](EFlightFoe Kind, float Lane, bool Elite){ SpawnEnemy(Kind, Lane, Elite); });
	if (HUD.Phase != EThunderHUDPhase::Flying) return;
	bFocus = bPrecision;
	TickCombat(Dt);
	const FVector2D Input = Movement.GetClampedToMaxSize(1.);
	if (FMath::Abs(Input.Y) > .1) SlideSign = FMath::Sign(Input.Y);
	Player += Input * (bPrecision ? 225 : 550) * TurnMultiplier() * Dt;
	if (DodgeTime > 0) Player += (Input.IsNearlyZero() ? FVector2D(0, SlideSign) : Input) * 470 * Dt;
	if (SlideTime > 0) Player.Y += SlideSign * 840 * Dt;
	Player.X = FMath::Clamp(Player.X, -548., 480.);
	Player.Y = FMath::Clamp(Player.Y, -875., 875.);
	if (HasIslandCover())
		for (int32 Rock = 0; Rock < FlightCover::Count; ++Rock)
			Player = FlightCover::Outside(Player, FlightCover::Classic(Rock), PlayerRadius);
	Bank = FMath::FInterpTo(Bank, Input.Y * 29.f, Dt, 8.f);
	for (int32 I = Sparks.Num() - 1; I >= 0; --I)
	{
		auto& S = Sparks[I];
		S.Pos += S.Velocity * Dt;
		S.Life -= Dt;
		if (S.Life <= 0) Sparks.RemoveAtSwap(I);
	}
	for (int32 I = Impacts.Num() - 1; I >= 0; --I)
		if ((Impacts[I].Life -= Dt) <= 0) Impacts.RemoveAtSwap(I);
	UpdateEnemies(Dt);
	if (HUD.Phase != EThunderHUDPhase::Flying) return;
	for (int32 I = 0; I < 3; ++I)
	{
		if (bSortie)
		{
			const bool bHasLock = Armory.Slots[I].Kind != EArmWeapon::Seeker || Enemies.ContainsByPredicate([&](const FFlightEnemy& E)
			{
				const FVector2D Delta = E.Pos - Player;
				return Delta.SizeSquared() <= FMath::Square(bLockModule ? 1350.f : 950.f)
					&& Delta.GetSafeNormal().X >= FlightCombat::LockDot(bLockModule) && CoverEntry(Player, E.Pos) > 1.;
			});
			if (TrySortieWeapon(I, bHasLock)) FireWeapon(I);
			continue;
		}
		WeaponTimers[I] -= Dt;
		if (Armory.Slots[I].Rank <= 0 || WeaponTimers[I] > 0) continue;
		FireWeapon(I);
		WeaponTimers[I] = Armory.Cooldown(I);
	}
	UpdateShots(Dt);
	if (bSortie && HUD.ManeuverHint.IsEmpty() && HUD.Phase == EThunderHUDPhase::Flying)
	{
		const FFlightEnemy* Nearest = nullptr;
		double Distance = TNumericLimits<double>::Max();
		for (const auto& E : Enemies)
		{
			const double D = FVector2D::DistSquared(Player, E.Pos);
			if (D < Distance) { Distance = D; Nearest = &E; }
		}
		if (Nearest) HUD.ManeuverHint = FlightCombat::Callout(FlightCombat::Role(Nearest->Kind, Nearest->Id));
	}
}
