#include "FlightRun.h"
#include "FlightCover.h"
#include "FlightFreeMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
constexpr EAutomationTestFlags RouteFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

int32 FindBranch(const FFlightRun& Run, const TCHAR* Name)
{
	return Run.HUD.Choices.IndexOfByPredicate([Name](const FThunderHUDChoice& Card) { return Card.Name == Name; });
}

// Exercise the same encounter director used by both flight simulations. A destroyed objective
// is reported after the spawn callback returns, as it would be on a projectile impact.
void FlyToDecision(FFlightRun& Run, bool bCompleteObjective = true)
{
	for (int32 Second = 0; Second < 120 && Run.HUD.Phase == EThunderHUDPhase::Flying; ++Second)
	{
		bool bTarget = false;
		Run.TickCampaign(1.f, 0, [&](EFlightFoe Kind, float, bool) { bTarget |= Kind == EFlightFoe::Objective; });
		if (bTarget && bCompleteObjective) Run.AwardKill(EFlightFoe::Objective);
	}
}

void EnterFirstBranch(FFlightRun& Run, const TCHAR* Branch)
{
	FlyToDecision(Run);
	Run.SelectUpgrade(0);
	Run.ChooseRoute(FindBranch(Run, Branch));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightSortieRouteTest, "ThunderFlight.Sortie.RouteAndSupport", RouteFlags)
bool FFlightSortieRouteTest::RunTest(const FString& Parameters)
{
	for (const bool bRelay : {true, false})
	{
		FFlightRun Run;
		Run.Reset(113);
		Run.Armory.ConfigureSortie(EArmAffix::Precision);
		Run.LaunchSortie(EThunderFlightMode::Classic, 1);
		TestEqual(TEXT("Patrol is first of five visited nodes"), Run.RouteStep, 1);
		FlyToDecision(Run);
		if (!TestTrue(TEXT("Clearing patrol awards one protocol"), Run.HUD.Phase == EThunderHUDPhase::Upgrade)) return false;
		TestTrue(TEXT("Reroll works during a protocol pick"), Run.RerollProtocols());
		TestEqual(TEXT("Reroll is spent"), Run.ProtocolRerolls, 1);
		Run.SelectUpgrade(0);
		TestEqual(TEXT("Two supply branches"), Run.HUD.Choices.Num(), 2);
		Run.ChooseRoute(9);
		TestTrue(TEXT("Invalid selection cannot advance"), Run.HUD.Phase == EThunderHUDPhase::Route);
		const int32 SalvageIndex = FindBranch(Run, TEXT("残骸打捞"));
		Run.ChooseRoute(SalvageIndex);
		FlyToDecision(Run);
		TestTrue(TEXT("Successful salvage registers permanent plasma"), Run.RecoveredWeapon == EArmWeapon::Plasma);
		Run.SelectUpgrade(0);
		TestTrue(TEXT("Midpoint is safe and offers three relics"), Run.RouteStep == 3 &&
			Run.HUD.Phase == EThunderHUDPhase::Service && Run.HUD.Choices.Num() == 3);
		Run.SelectUpgrade(0);
		Run.ChooseRoute(FindBranch(Run, bRelay ? TEXT("雷达阵列") : TEXT("重装精英")));
		TestEqual(TEXT("The map remembers the chosen supply branch beyond service"), Run.BranchTaken[0], SalvageIndex);
		FlyToDecision(Run);
		Run.SelectUpgrade(0);
		if (!bRelay)
		{
			TestTrue(TEXT("Elite yields permanent skill and a bonus protocol"), Run.RecoveredSkill == 1 &&
				Run.RecoveredWeapon == EArmWeapon::Arc && Run.HUD.Phase == EThunderHUDPhase::Upgrade);
			Run.SelectUpgrade(0);
		}
		if (!TestEqual(TEXT("Reached boss without both mutually exclusive detours"), Run.RouteStep, 5)) return false;
		TestEqual(TEXT("Facility status matches completed objective"), Run.bSupportDisabled, bRelay);
		int32 Bosses = 0, Escorts = 0;
		for (int32 S = 0; S < 90; ++S)
			Run.TickCampaign(1.f, 1, [&](EFlightFoe Kind, float, bool)
			{
				if (Kind == EFlightFoe::Commander) ++Bosses;
				else ++Escorts;
			});
		TestEqual(TEXT("Single flagship"), Bosses, 1);
		TestEqual(TEXT("Radar controls two actual pairs of reinforcements"), Escorts, bRelay ? 0 : 4);
		Run.AwardKill(EFlightFoe::Commander);
		TestTrue(TEXT("Win earns full settlement and permanent reward"), Run.HUD.Phase == EThunderHUDPhase::Victory &&
			Run.SettledParts == Run.PendingParts && Run.RecoveredWeapon == EArmWeapon::Lance && Run.RecoveredSkill == 2);
		const int32 Settled = Run.SettledParts;
		Run.AwardKill(EFlightFoe::Commander);
		Run.ReturnFromSortie(false);
		TestEqual(TEXT("Victory settles once"), Run.SettledParts, Settled);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightSortieSettlementTest, "ThunderFlight.Sortie.ReturnAndDefeat", RouteFlags)
bool FFlightSortieSettlementTest::RunTest(const FString& Parameters)
{
	FFlightRun Run;
	Run.Reset(7);
	Run.Armory.ConfigureSortie(EArmAffix::Precision);
	Run.LaunchSortie(EThunderFlightMode::FreeFlight, 1);
	EnterFirstBranch(Run, TEXT("运输截击"));
	Run.ReturnFromSortie(true);
	TestTrue(TEXT("Returning with full cargo requires service"), Run.HUD.Phase == EThunderHUDPhase::Flying);
	FFlightRun Successful = Run;
	FlyToDecision(Successful);
	FlyToDecision(Run, false);
	TestEqual(TEXT("Timed out transport loses its bonus only"), Successful.PendingParts - Run.PendingParts, 18);
	Run.SelectUpgrade(0);
	if (!TestTrue(TEXT("Failed side objective still reaches service"), Run.HUD.Phase == EThunderHUDPhase::Service)) return false;
	Run.ReturnFromSortie(true);
	TestTrue(TEXT("Safe return banks collected parts and skips the boss"), Run.SettledParts == Run.PendingParts &&
		Run.HUD.Phase == EThunderHUDPhase::Returned && Run.RecoveredSkill == INDEX_NONE);
	Successful.SelectUpgrade(0);
	Successful.SelectUpgrade(0);
	Successful.ChooseRoute(FindBranch(Successful, TEXT("重装精英")));
	FFlightRun Abandoned = Successful;
	FFlightRun Extracting = Successful;
	Extracting.TickExtraction(2.f, true, true);
	Extracting.TickExtraction(.1f, true, false);
	TestEqual(TEXT("A nearby threat interrupts extraction"), Extracting.ExtractionTime, 0.f);
	Extracting.TickExtraction(2.f, true, true);
	TestTrue(TEXT("Extraction needs a continuous clear window"), Extracting.HUD.Phase == EThunderHUDPhase::Flying);
	Extracting.TickExtraction(.5f, true, true);
	TestTrue(TEXT("Flying extraction banks half the cargo"), Extracting.HUD.Phase == EThunderHUDPhase::Returned &&
		Extracting.SettledParts == Extracting.PendingParts / 2);
	Successful.TakeHit(1000);
	Abandoned.HUD.Phase = EThunderHUDPhase::Paused;
	Abandoned.ReturnFromSortie(false);
	TestTrue(TEXT("Death and abandonment settle half exactly once"), Successful.HUD.Phase == EThunderHUDPhase::Defeat &&
		Abandoned.HUD.Phase == EThunderHUDPhase::Returned && Successful.SettledParts == Successful.PendingParts / 2 &&
		Successful.SettledParts == Abandoned.SettledParts);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFlightSortieCoverTest, "ThunderFlight.Sortie.IslandCover", RouteFlags)
bool FFlightSortieCoverTest::RunTest(const FString& Parameters)
{
	const auto Rock = FlightCover::Classic(0);
	const FVector2D Near = Rock.Center - FVector2D(160, 0), Far = Rock.Center + FVector2D(160, 0);
	TestTrue(TEXT("Central route between both rocks is open"), FlightCover::ClassicEntry({-500, 0}, {500, 0}) > 1.);
	TestTrue(TEXT("Line crossing a pillar is blocked"), FlightCover::ClassicEntry(Near, Far) < 1.);
	const FVector2D Beside(0, Rock.Radius + 10.);
	TestTrue(TEXT("Flanking restores the line"), FlightCover::ClassicEntry(Near + Beside, Far + Beside) > 1.);
	const auto Tower = FlightCover::Airspace(0, {0,0,820}, {1,0});
	TestTrue(TEXT("Climbing over tower restores sight"), FlightCover::Entry(FVector(Tower.Center - FVector2D(500,0), Tower.Top + 5),
		FVector(Tower.Center + FVector2D(500,0), Tower.Top + 5), Tower) > 1.);
	TestTrue(TEXT("Descending ray meets tower roof"), FlightCover::Entry(FVector(Tower.Center, Tower.Top + 5),
		FVector(Tower.Center, Tower.Top - 5), Tower) < 1.);

	FFlightRun Run;
	Run.Reset(42);
	Run.Armory.ConfigureSortie(EArmAffix::Precision);
	Run.LaunchSortie(EThunderFlightMode::Classic, 1);
	Run.bAutoMain = false;
	Run.Player = Far;
	Run.Shots.Add({EFlightShot::Hostile, Near, {640, 0}, 15.f, 5.f});
	const float StartHP = Run.HUD.HP;
	for (int32 Tick = 0; Tick < 35; ++Tick) Run.Step(1.f / 60, FVector2D::ZeroVector, false);
	TestTrue(TEXT("Incoming live projectile stops at the pillar"), Run.HUD.HP == StartHP && Run.Shots.IsEmpty());
	Run.Player = Far + Beside;
	Run.Shots.Add({EFlightShot::Hostile, Near + Beside, {640, 0}, 15.f, 5.f});
	for (int32 Tick = 0; Tick < 35; ++Tick) Run.Step(1.f / 60, FVector2D::ZeroVector, false);
	TestTrue(TEXT("Projectile in open lane reaches the pilot"), Run.HUD.HP < StartHP);

	FFlightRun Air;
	Air.Reset(21);
	Air.Armory.ConfigureSortie(EArmAffix::Precision);
	Air.LaunchSortie(EThunderFlightMode::FreeFlight, 1);
	Air.bAutoMain = false;
	FFlightFreeMode Free;
	Free.ResetSimulation(21);
	FFreeFlightInput Input;
	Free.Step(1.f / 60.f, Input, Air);
	// Sweep through the complete cylinder in one tick to catch tunnelling.
	FFreeShot Shot;
	Shot.Position = FVector(Tower.Center - FVector2D(400,0), Tower.Top - 10);
	Shot.Velocity = {48000,0,0};
	Shot.Spec.Life = 2.f;
	Free.Shots.Add(Shot);
	Free.Step(1.f / 60.f, Input, Air);
	TestTrue(TEXT("Free-flight swept shot stops at tower"), Free.Shots.IsEmpty());
	Shot.Position.Z = Tower.Top + 20;
	Free.Shots.Add(Shot);
	Free.Step(1.f / 60.f, Input, Air);
	TestEqual(TEXT("Free-flight shot passes above tower"), Free.Shots.Num(), 1);
	return true;
}
#endif
