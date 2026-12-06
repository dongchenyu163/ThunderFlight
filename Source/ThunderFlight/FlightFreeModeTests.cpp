#include "FlightFreeMode.h"
#include "FlightHangar.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace FreeFlightTest
{
constexpr float Frame = 1.f / 60.f;
constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

struct FSortie
{
	FFlightRun Run;
	FFlightFreeMode Flight;

	explicit FSortie(int32 Seed = 42)
	{
		Run.Reset(Seed);
		Flight.ResetSimulation(Seed);
		Run.Launch(EThunderFlightMode::FreeFlight);
	}

	void Fly(const FFreeFlightInput& Input, int32 Frames)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			Flight.Step(Frame, Input, Run);
		}
	}
};

int32 ChooseCard(const FFlightArmory& Armory)
{
	int32 Best = 0, BestValue = -1;
	for (int32 I = 0; I < Armory.Rewards.Num(); ++I)
	{
		const FFlightArmReward& Reward = Armory.Rewards[I];
		int32 Value = 0;
		switch (Reward.Type)
		{
		case EArmReward::Relic:
			Value = Armory.RelicRank(Reward.Relic) == 0 ? 35 : 20;
			if (Reward.Relic == EArmRelic::Chamber) Value += 4;
			break;
		case EArmReward::Affix:
			Value = Reward.Affix == EArmAffix::Hull ? 45 : 20;
			Value += Reward.Tier;
			break;
		case EArmReward::Install:
			Value = Armory.Slots[Reward.Slot].Rank == 0 ? 60 : 1;
			break;
		case EArmReward::RankUp: Value = 23; break;
		case EArmReward::Evolve: Value = Reward.Path == EArmPath::Focus ? 40 : 30; break;
		}
		if (Value > BestValue) { Best = I; BestValue = Value; }
	}
	return Best;
}

FFreeFlightInput Chase(const FFlightFreeMode& Flight, bool bMissionTargets = false)
{
	const FVector Forward = Flight.Rotation.GetForwardVector();
	FFreeFlightInput Input;
	const FFreeEnemy* Target = nullptr;
	double Best = -DBL_MAX;
	for (const FFreeEnemy& Foe : Flight.Enemies)
	{
		const FVector Offset = Foe.Position - Flight.Position;
		const double Dot = FVector::DotProduct(Offset.GetSafeNormal(), Forward);
		const double Score = Dot - Offset.Size() / 7500. + (Foe.Kind == EFlightFoe::Commander ? 2. : 0.)
			+ (bMissionTargets && Foe.Kind == EFlightFoe::Objective ? 4. : 0.);
		if (Score > Best) { Target = &Foe; Best = Score; }
	}
	const FRotator Current = Flight.Rotation.Rotator();
	const FRotator Goal = Target ? (Target->Position - Flight.Position).Rotation() : FRotator(0, Current.Yaw, 0);
	const double YawGap = FMath::FindDeltaAngleDegrees(Current.Yaw, Goal.Yaw);
	auto KeyAxis = [](double Error) { return FMath::Abs(Error) < 1.6 ? 0.f : Error > 0. ? 1.f : -1.f; };
	Input.Yaw = KeyAxis(YawGap);
	Input.Pitch = KeyAxis(FMath::FindDeltaAngleDegrees(Current.Pitch, Goal.Pitch));
	Input.bBrake = Target && (FMath::Abs(YawGap) > 20 || FVector::DistSquared(Target->Position, Flight.Position) < 2200. * 2200.);

	for (const FFreeShot& Shot : Flight.Shots)
	{
		if (!Shot.bHostile) continue;
		const FVector Relative = Shot.Position - Flight.Position;
		const FVector Velocity = Shot.Velocity - Forward * Flight.Speed;
		const double CrossTime = -FVector::DotProduct(Relative, Velocity) / FMath::Max(1., Velocity.SizeSquared());
		if (CrossTime <= 0. || CrossTime > .7) continue;
		const FVector Closest = Relative + Velocity * CrossTime;
		if (Closest.SizeSquared() > 100. * 100.) continue;
		Input.Yaw = FVector::DotProduct(Closest, Flight.Rotation.GetRightVector()) >= 0. ? -1 : 1;
		Input.bBrake = false;
		Input.bBoost = true;
		break;
	}
	return Input;
}

FVector2D TrackLane(FFlightRun& Run)
{
	const FFlightEnemy* Best = nullptr;
	double BestScore = -DBL_MAX;
	for (const auto& E : Run.Enemies)
	{
		if (E.Pos.X <= Run.Player.X) continue;
		const double Priority = E.Kind == EFlightFoe::Objective || E.Kind == EFlightFoe::Commander ? 3000. : 0.;
		const double Score = Priority - (E.Pos - Run.Player).Size();
		if (Score > BestScore) { Best = &E; BestScore = Score; }
	}
	double Side = FMath::Clamp(((Best ? Best->Pos.Y : 0.) - Run.Player.Y) / 18., -1., 1.);
	for (const auto& S : Run.Shots)
	{
		if (S.Kind != EFlightShot::Hostile || S.Velocity.X >= -1.) continue;
		const double Time = (Run.Player.X - S.Pos.X) / S.Velocity.X;
		if (Time <= 0 || Time > .30) continue;
		const double Gap = Run.Player.Y - (S.Pos.Y + S.Velocity.Y * Time);
		if (FMath::Abs(Gap) < 50.)
		{
			Side = Gap >= 0 ? 1. : -1.;
			if (Time < .18 && FMath::Abs(Gap) < 32.) Run.Evade();
			break;
		}
	}
	return {0, Side > .15 ? 1. : Side < -.15 ? -1. : 0.};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFreeControlsTest, "ThunderFlight.FreeFlight.Controls", FreeFlightTest::Flags)

bool FFreeControlsTest::RunTest(const FString& Parameters)
{
	using namespace FreeFlightTest;
	FFreeFlightInput Input;
	Input.bFire = false;
	FSortie Climb;
	const FVector Takeoff = Climb.Flight.Position;
	Input.Pitch = 1;
	Climb.Fly(Input, 45);
	TestTrue(TEXT("Pitch up climbs while travelling forward"), Climb.Flight.Position.Z > Takeoff.Z + 100 && Climb.Flight.Position.X > Takeoff.X + 100);

	Input.Pitch = 0;
	Input.Yaw = 1;
	FSortie Turn;
	Turn.Fly(Input, 60);
	TestTrue(TEXT("Yaw changes heading and world-space travel"), Turn.Flight.Position.Y > 100 && Turn.Flight.Rotation.GetForwardVector().Y > .7);

	Input.Yaw = 0;
	Input.Roll = 1;
	FSortie Roll;
	double LowestUp = 1;
	for (int32 I = 0; I < 160; ++I)
	{
		Roll.Fly(Input, 1);
		LowestUp = FMath::Min(LowestUp, Roll.Flight.Rotation.GetUpVector().Z);
	}
	TestTrue(TEXT("Full roll passes inverted and returns upright"), LowestUp < -.98 && Roll.Flight.Rotation.GetUpVector().Z > .98);
	TestTrue(TEXT("Rolling preserves forward flight"), Roll.Flight.Rotation.GetForwardVector().X > .99);

	Input.Roll = 0;
	Input.bBoost = true;
	FSortie Throttle;
	const float Cruise = Throttle.Flight.Speed;
	Throttle.Fly(Input, 60);
	TestTrue(TEXT("Boost increases speed"), Throttle.Flight.Speed > Cruise * 1.3f);
	Input.bBoost = false;
	Input.bBrake = true;
	Throttle.Fly(Input, 90);
	TestTrue(TEXT("Braking reduces speed below cruise"), Throttle.Flight.Speed < Cruise * .8f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFreeContactTest, "ThunderFlight.FreeFlight.SpatialCombat", FreeFlightTest::Flags)

bool FFreeContactTest::RunTest(const FString& Parameters)
{
	using namespace FreeFlightTest;
	FSortie Flight;
	FFreeFlightInput Input;
	Input.Pitch = .45f;
	Flight.Fly(Input, 34);
	if (!TestTrue(TEXT("Campaign spawned a 3D opponent"), !Flight.Flight.Enemies.IsEmpty())) return false;
	TestTrue(TEXT("Aircraft occupy altitude above the sea"), Flight.Flight.Enemies[0].Position.Z > Flight.Flight.Position.Z);
	TestTrue(TEXT("A climbing fighter emits a projectile with vertical velocity"),
		Flight.Flight.Shots.ContainsByPredicate([](const FFreeShot& S) { return !S.bHostile && S.Velocity.Z > 100; }));

	FSortie Contact;
	auto PlaceHostile = [&](FVector Offset)
	{
		FFreeShot& Shot = Contact.Flight.Shots.AddDefaulted_GetRef();
		Shot.bHostile = true;
		Shot.Position = Contact.Flight.Position + Offset;
		Shot.Spec.Damage = 20;
		Shot.Spec.Life = 1;
	};
	Input = {};
	Input.bFire = false;
	PlaceHostile(FVector(10, 0, 220));
	Contact.Fly(Input, 1);
	TestEqual(TEXT("A projectile over the airplane misses"), Contact.Run.HUD.HP, Contact.Run.HUD.MaxHP);
	PlaceHostile(FVector(16, 0, 0));
	Contact.Fly(Input, 1);
	TestTrue(TEXT("A projectile at the airplane damages hull"), Contact.Run.HUD.HP < Contact.Run.HUD.MaxHP);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFreeSortieTest, "ThunderFlight.FreeFlight.FullSortie", FreeFlightTest::Flags)

bool FFreeSortieTest::RunTest(const FString& Parameters)
{
	using namespace FreeFlightTest;
	FSortie Sortie;
	int32 Refits = 0;
	for (int32 I = 0; I < 20 * 60 * 60; ++I)
	{
		const EThunderHUDPhase Phase = Sortie.Run.HUD.Phase;
		if (Phase == EThunderHUDPhase::Upgrade || Phase == EThunderHUDPhase::Loadout)
		{
			if (Phase == EThunderHUDPhase::Loadout) ++Refits;
			Sortie.Run.SelectUpgrade(ChooseCard(Sortie.Run.Armory));
		}
		if (Sortie.Run.HUD.Phase != EThunderHUDPhase::Flying) break;
		Sortie.Fly(Chase(Sortie.Flight), 1);
	}
	const FThunderHUDState& HUD = Sortie.Run.HUD;
	AddInfo(FString::Printf(TEXT("Seed 42, %.1f s, sector %d wave %d, %d kills, LV %d, hull %.0f / %.0f."),
		Sortie.Run.FlightTime, HUD.Sector, HUD.Wave, HUD.Kills, HUD.Level, HUD.HP, HUD.MaxHP));
	TestTrue(TEXT("Starter aircraft earns levels in 3D combat"), HUD.Kills > 0 && HUD.Level > 1);
	TestEqual(TEXT("Pilot refits between all sectors"), Refits, HUD.SectorCount - 1);
	TestTrue(TEXT("Normal weapons and player inputs can finish the campaign"), HUD.Phase == EThunderHUDPhase::Victory);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStarterCoastTest, "ThunderFlight.Sortie.StarterCoastPlaythrough", FreeFlightTest::Flags)
bool FStarterCoastTest::RunTest(const FString& Parameters)
{
	using namespace FreeFlightTest;
	const FFlightHangar Hangar;
	if (!TestTrue(TEXT("Fresh hangar has a legal starter aircraft"), Hangar.Problem(Hangar.Fit).IsEmpty())) return false;
	for (auto Mode : {EThunderFlightMode::Classic, EThunderFlightMode::FreeFlight})
	{
		FFlightRun Run;
		FFlightFreeMode Flight;
		Run.Reset(42);
		Flight.ResetSimulation(42);
		FFlightGunSlot Starter[3];
		Hangar.MakeSlots(Hangar.Fit, Starter);
		Run.Armory.ConfigureSortie(Hangar.Fit.School);
		Run.Armory.RefitSortie(Starter, Hangar.Fit.School, Hangar.Fit.bLight);
		Run.Armory.FillHUD(Run.HUD);
		Run.HUD.HP = Run.HUD.MaxHP;
		Run.bCoolingModule = Hangar.Fit.HasModule(1);
		Run.SkillIndex = Hangar.Fit.Skill;
		Run.LaunchSortie(Mode, Hangar.Sector);
		for (int32 Tick = 0; Tick < 60 * 600; ++Tick)
		{
			if (Run.HUD.Phase == EThunderHUDPhase::Upgrade || Run.HUD.Phase == EThunderHUDPhase::Service)
			{
				Run.SelectUpgrade(0);
				continue;
			}
			if (Run.HUD.Phase == EThunderHUDPhase::Route)
			{
				const TCHAR* Branch = Run.RouteStep == 1 ? TEXT("残骸打捞") : TEXT("雷达阵列");
				const int32 Choice = Run.HUD.Choices.IndexOfByPredicate([&](const auto& C){ return C.Name == Branch; });
				if (!TestTrue(TEXT("Mission map offers the selected branch"), Choice != INDEX_NONE)) return false;
				Run.ChooseRoute(Choice);
				continue;
			}
			if (Run.HUD.Phase != EThunderHUDPhase::Flying) break;
			Run.SetFireInput(true, Run.Heat < 82.f, false);
			if (Mode == EThunderFlightMode::Classic)
			{
				const FVector2D Axis = TrackLane(Run);
				Run.Step(Frame, Axis, false);
			}
			else
			{
				const FFreeFlightInput Input = Chase(Flight, true);
				if (Input.bBoost) Run.Evade();
				Flight.Step(Frame, Input, Run);
			}
		}
		const FString ModeName = Mode == EThunderFlightMode::Classic ? TEXT("Classic") : TEXT("Free flight");
		AddInfo(FString::Printf(TEXT("%s starter sortie, seed 42: %.1f seconds, step %d, %d kills, %.0f hull, %.0f boss hull, %d weakpoint hits."),
			*ModeName, Run.FlightTime, Run.RouteStep, Run.HUD.Kills, Run.HUD.HP, Run.HUD.BossHP, Run.WeakHits));
		TestTrue(ModeName + TEXT(" disabled the radar by actual projectile impacts"), Run.bSupportDisabled);
		TestTrue(ModeName + TEXT(" defeated the flagship through normal controls"), Run.HUD.Phase == EThunderHUDPhase::Victory &&
			Run.RouteStep == 5 && Run.WeakHits > 0 && Run.HUD.HP > 0);
	}
	return true;
}
#endif
