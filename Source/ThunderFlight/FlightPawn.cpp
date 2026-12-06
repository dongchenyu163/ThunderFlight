#include "FlightPawn.h"
#include "FlightArt.h"
#include "FlightCoast.h"
#include "FlightEffects.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
bool Action(APlayerController& PC, FName Name, bool bEdge)
{
	if (!PC.PlayerInput) return false;
	for (const FInputActionKeyMapping& M : PC.PlayerInput->GetKeysForAction(Name))
	{
		auto Held = [&](FKey L, FKey R){ return PC.IsInputKeyDown(L) || PC.IsInputKeyDown(R); };
		if ((M.bShift && !Held(EKeys::LeftShift,EKeys::RightShift)) || (M.bCtrl && !Held(EKeys::LeftControl,EKeys::RightControl)) ||
			(M.bAlt && !Held(EKeys::LeftAlt,EKeys::RightAlt)) || (M.bCmd && !Held(EKeys::LeftCommand,EKeys::RightCommand))) continue;
		if (bEdge ? PC.WasInputKeyJustPressed(M.Key) : PC.IsInputKeyDown(M.Key)) return true;
	}
	return false;
}
bool IsDebrief(EThunderHUDPhase P)
{
	return P == EThunderHUDPhase::Returned || P == EThunderHUDPhase::Victory || P == EThunderHUDPhase::Defeat;
}
}

AFlightPawn::AFlightPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("FlightDeck"));
	Airframe = CreateDefaultSubobject<USceneComponent>(TEXT("Pilot"));
	Airframe->SetupAttachment(RootComponent);
	FlightCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FlightCamera"));
	FlightCamera->SetupAttachment(RootComponent);
	FlightCamera->SetRelativeLocation(FVector(-536, 0, 2000));
	FlightCamera->SetRelativeRotation(FRotator(-75, 0, 0));
	FlightCamera->ProjectionMode = ECameraProjectionMode::Orthographic;
	FlightCamera->OrthoWidth = 2300;
	FlightCamera->AspectRatio = 16.f / 9;
	FlightCamera->bConstrainAspectRatio = true;
	FlightCamera->bAutoCalculateOrthoPlanes = false;
	FlightCamera->OrthoNearClipPlane = 100;
	FlightCamera->OrthoFarClipPlane = 5100;
	auto& Post = FlightCamera->PostProcessSettings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = AEM_Manual;
	Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Post.AutoExposureApplyPhysicalCameraExposure = false;
	Post.bOverride_AutoExposureBias = true;
	Post.AutoExposureBias = 0;
	Post.bOverride_MotionBlurAmount = true;
	Post.MotionBlurAmount = 0;
	Post.bOverride_VignetteIntensity = true;
	Post.VignetteIntensity = .15f;
	Post.bOverride_BloomIntensity = true;
	Post.BloomIntensity = .12f;

	auto MakeLight = [this](const TCHAR* Name, FRotator Direction, FColor Tint, float Intensity)
	{
		auto* Light = CreateDefaultSubobject<UDirectionalLightComponent>(Name);
		Light->SetupAttachment(RootComponent);
		Light->SetRelativeRotation(Direction);
		Light->SetLightColor(FLinearColor(Tint));
		Light->SetIntensity(Intensity);
		Light->SetCastShadows(false);
		return Light;
	};
	MakeLight(TEXT("Sun"), FRotator(-48, 38, 0), FColor(255, 242, 220), 5.0f)->SetForwardShadingPriority(1);
	MakeLight(TEXT("SkyFill"), FRotator(-32, -133, 0), FColor(183, 218, 255), 2.1f);
	for (int32 I = 0; I < 3; ++I)
	{
		auto* Strip = CreateDefaultSubobject<UProceduralMeshComponent>(*FString::Printf(TEXT("Coast%d"), I));
		Strip->SetupAttachment(RootComponent);
		Strip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Strip->SetCastShadow(false);
		Strip->SetCanEverAffectNavigation(false);
		Strips.Add(Strip);
	}
	Effects = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Tracers"));
	Effects->SetupAttachment(RootComponent);
	Effects->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Effects->SetCanEverAffectNavigation(false);
	Effects->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Facet(TEXT("/Game/Art/M_Facet.M_Facet"));
	FacetMaterial = Facet.Object;
	// Cook the engine base material used by the generated airframes.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Paint(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (Paint.Succeeded()) AirframePaint = Paint.Object;
	const TCHAR* SoundPaths[] = {
		TEXT("/Game/Audio/S_Fire.S_Fire"), TEXT("/Game/Audio/S_Hit.S_Hit"), TEXT("/Game/Audio/S_Burst.S_Burst"),
		TEXT("/Game/Audio/S_Damage.S_Damage"), TEXT("/Game/Audio/S_Upgrade.S_Upgrade"), TEXT("/Game/Audio/S_Victory.S_Victory")
	};
	for (const TCHAR* Path : SoundPaths)
	{
		ConstructorHelpers::FObjectFinder<USoundBase> Sound(Path);
		Sounds.Add(Sound.Object);
	}
}

void AFlightPawn::BeginPlay()
{
	Super::BeginPlay();
	SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	Archive.Load();
	Run.Reset(FMath::Rand());
	RefreshHUD(true);
	FlightArt::BuildAirframe(*this, *Airframe, FlightArt::EAirframe::Player);
	for (int32 I = 0; I < Strips.Num(); ++I)
	{
		Strips[I]->SetMaterial(0, FacetMaterial);
	}
	Effects->SetMaterial(0, FacetMaterial);
	RenderFormation();
}

void AFlightPawn::ResetToHangar()
{
	if (Run.HUD.Mode == EThunderFlightMode::FreeFlight) FreeFlight.Deactivate();
	Run.Reset(FMath::Rand());
	Sortie = {};
	bEditing = bAccounted = false;
	Notice.Reset();
	RefreshHUD(true);
	for (auto& Strip : Strips) Strip->SetVisibility(true);
	Effects->SetVisibility(true);
	Scroll = DisplayTime = Accumulator = 0;
	// Flush the outgoing formation before the next sortie can reuse enemy IDs.
	RenderFormation();
}

void AFlightPawn::Launch(EThunderFlightMode Mode, bool bLegacy)
{
	if (!Archive.InFlight.IsEmpty()) { ResumeSortie(); return; }
	Notice.Reset();
	if (bLegacy) Run.Launch(Mode);
	else
	{
		if (!Archive.Hangar.Problem(Archive.Hangar.Fit).IsEmpty()) { OpenWorkshop(); return; }
		Sortie.Seed = Run.Dice.GetInitialSeed();
		ApplyFit(Archive.Hangar.Fit, true);
		Run.LaunchSortie(Mode, Archive.Hangar.Sector);
	}
	SetFlightView(Mode, Run.Dice.GetInitialSeed());
	if (!bLegacy) Checkpoint();
}

void AFlightPawn::SetFlightView(EThunderFlightMode Mode, int32 Seed)
{
	if (Mode == EThunderFlightMode::FreeFlight)
	{
		for (auto& Strip : Strips) Strip->SetVisibility(false);
		Effects->SetVisibility(false);
		Airframe->SetRelativeScale3D(FVector::OneVector);
		Airframe->SetVisibility(true, true);
		FreeFlight.Reset(*this, *Airframe, *FlightCamera, FacetMaterial, Seed);
	}
}

void AFlightPawn::ReadMenuInput(APlayerController& PC)
{
	if (bEditing) { WorkshopInput(PC); return; }
	const auto Press = [&](const FKey& K){ return PC.WasInputKeyJustPressed(K); };
	const bool bShift = PC.IsInputKeyDown(EKeys::LeftShift) || PC.IsInputKeyDown(EKeys::RightShift);
	int32 Choice = INDEX_NONE;
	const FKey Numbers[] = {EKeys::One, EKeys::Two, EKeys::Three};
	const FKey NumPad[] = {EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree};
	for (int32 I = 0; I < 3; ++I) if (Press(Numbers[I]) || Press(NumPad[I])) Choice = I;
	if (Run.bSortie && !IsDebrief(Run.HUD.Phase) && Run.HUD.Phase != EThunderHUDPhase::Flying && Press(EKeys::X))
	{
		if (Checkpoint()) ResetToHangar();
		return;
	}
	switch (Run.HUD.Phase)
	{
	case EThunderHUDPhase::Briefing:
		if (Press(EKeys::Enter)) Launch(EThunderFlightMode::Classic, bShift);
		else if (bCannotResume && Press(EKeys::M))
		{
			Archive.InFlight.Reset();
			bCannotResume = false;
			Notice = TEXT("已返回永久机库");
			Checkpoint();
		}
		else if (Archive.InFlight.IsEmpty())
		{
			if (Press(EKeys::F)) Launch(EThunderFlightMode::FreeFlight, bShift);
			else if (Press(EKeys::H)) OpenWorkshop();
			else if (Press(EKeys::Left) || Press(EKeys::Right))
			{
				auto& H = Archive.Hangar;
				H.Sector = 1 + (H.Sector - 1 + H.Unlocked + (Press(EKeys::Left) ? -1 : 1)) % H.Unlocked;
				Checkpoint();
			}
		}
		break;
	case EThunderHUDPhase::Flying:
		if (Press(EKeys::P)) Run.HUD.Phase = EThunderHUDPhase::Paused;
		else if (Run.bSortie)
		{
			Run.SetFireInput(Action(PC,TEXT("SortieMain"),false), Action(PC,TEXT("SortieLeft"),false), Action(PC,TEXT("SortieRight"),false));
			if (Action(PC,TEXT("SortieAuto"),true)) Run.bAutoMain = !Run.bAutoMain;
			if (Action(PC,TEXT("SortieSkill"),true)) Run.ActivateSkill();
			if (Action(PC,TEXT("SortieEvade"),true)) Run.Evade();
		}
		break;
	case EThunderHUDPhase::Paused:
		if (PC.WasInputKeyJustPressed(EKeys::P)) Run.HUD.Phase = EThunderHUDPhase::Flying;
		else if (Press(EKeys::M))
		{
			if (Run.bSortie) Run.ReturnFromSortie(false);
			else ResetToHangar();
		}
		break;
	case EThunderHUDPhase::Route:
		if (Choice != INDEX_NONE) Run.ChooseRoute(Choice);
		break;
	case EThunderHUDPhase::Service:
		if (Press(EKeys::M)) Run.ReturnFromSortie(true);
		else if (Press(EKeys::H)) OpenWorkshop();
		else if (!PC.IsInputKeyDown(EKeys::Tab) && Choice != INDEX_NONE) Run.SelectUpgrade(Choice);
		break;
	case EThunderHUDPhase::Loadout:
	case EThunderHUDPhase::Upgrade:
		if (PC.IsInputKeyDown(EKeys::Tab)) break;
		if (Choice != INDEX_NONE) { Run.SelectUpgrade(Choice); if (Run.bSortie) bNeedsSave = true; }
		else if (Press(EKeys::Z) && Run.bSortie && Run.RerollProtocols()) bNeedsSave = true;
		break;
	case EThunderHUDPhase::Returned:
	case EThunderHUDPhase::Defeat:
	case EThunderHUDPhase::Victory:
		if (PC.WasInputKeyJustPressed(EKeys::R))
		{
			const auto Mode = Run.HUD.Mode;
			const bool bLegacy = !Run.bSortie;
			if (bNeedsSave && !Checkpoint()) break;
			ResetToHangar();
			Launch(Mode, bLegacy);
		}
		else if (Press(EKeys::M) && (!bNeedsSave || Checkpoint())) ResetToHangar();
		break;
	default: break;
	}
}

void AFlightPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	auto* PC = Cast<APlayerController>(GetController());
	if (!PC || !PC->IsLocalController()) return;
	const EThunderHUDPhase PreviousPhase = Run.HUD.Phase;
	ReadMenuInput(*PC);
	auto Down = [PC](const FKey& A, const FKey& B) { return PC->IsInputKeyDown(A) || PC->IsInputKeyDown(B); };
	const FVector2D Move(int32(Down(EKeys::W, EKeys::Up)) - int32(Down(EKeys::S, EKeys::Down)),
		int32(Down(EKeys::D, EKeys::Right)) - int32(Down(EKeys::A, EKeys::Left)));
	const bool bFocus = Down(EKeys::LeftShift, EKeys::RightShift);
	const bool bFree = Run.HUD.Mode == EThunderFlightMode::FreeFlight;
	const bool bExtracting = Run.bSortie && Action(*PC, TEXT("SortieExtract"), false);
	FFreeFlightInput Stick;
	Stick.Pitch = Move.X;
	Stick.Yaw = Move.Y;
	Stick.Roll = int32(PC->IsInputKeyDown(EKeys::E)) - int32(PC->IsInputKeyDown(EKeys::Q));
	Stick.bBoost = bFocus;
	Stick.bBrake = Down(EKeys::LeftControl, EKeys::RightControl);
	constexpr float Step = 1.f / 60;
	Accumulator += FMath::Min(DeltaTime, .2f);
	while (Accumulator >= Step)
	{
		const bool bFlying = Run.HUD.Phase == EThunderHUDPhase::Flying;
		const bool bBrief = Run.HUD.Phase == EThunderHUDPhase::Briefing;
		if (bFlying || bBrief)
		{
			DisplayTime += Step;
			Scroll = FMath::Fmod(Scroll + Step * (bBrief ? 33.f : 130.f), 5400.f);
		}
		if (bFree)
		{
			if (bFlying) FreeFlight.Step(Step, Stick, Run);
		}
		else Run.Step(Step, Move, bFocus);
		if (bFlying && Run.bSortie)
		{
			bool bClear = true;
			if (bExtracting && bFree)
				bClear = !FreeFlight.Enemies.ContainsByPredicate([&](const auto& E){return FVector::DistSquared(E.Position, FreeFlight.Position) < FMath::Square(1050.);})
					&& !FreeFlight.Shots.ContainsByPredicate([&](const auto& S){return S.bHostile && FVector::DistSquared(S.Position, FreeFlight.Position) < FMath::Square(700.);});
			else if (bExtracting)
				bClear = !Run.Enemies.ContainsByPredicate([&](const auto& E){return FVector2D::DistSquared(E.Pos, Run.Player) < FMath::Square(350.);})
					&& !Run.Shots.ContainsByPredicate([&](const auto& S){return S.Kind == EFlightShot::Hostile && FVector2D::DistSquared(S.Pos, Run.Player) < FMath::Square(230.);});
			Run.TickExtraction(Step, bExtracting, bClear);
		}
		Accumulator -= Step;
	}
	if (bFree) FreeFlight.Render(Run);
	else RenderFormation();
	ProcessAwards();
	SinceSave += DeltaTime;
	if (Run.bSortie && (PreviousPhase != Run.HUD.Phase || bNeedsSave || (!bAccounted && SinceSave >= 15.f)))
		Checkpoint();
	RefreshHUD();
	PlayCues();
	if (AThunderHUD* HUD = Cast<AThunderHUD>(PC->GetHUD())) HUD->State = Run.HUD;
}

void AFlightPawn::RenderFormation()
{
	for (int32 I = 0; I < Strips.Num(); ++I)
	{
		if (CoastSector != Run.HUD.Sector) FlightCoast::BuildStrip(*Strips[I], I, Run.HUD.Sector);
		Strips[I]->SetRelativeLocation(FVector(FMath::Fmod(7200.f + 1800.f * I - Scroll, 5400.f) - 2700.f, 0, 0));
	}
	CoastSector = Run.HUD.Sector;
	const bool bBrief = Run.HUD.Phase == EThunderHUDPhase::Briefing;
	Airframe->SetRelativeScale3D(FVector(bBrief ? 3.65f : 1.f));
	Airframe->SetRelativeLocation(bBrief ? FVector(20, 445, 68 + 5 * FMath::Sin(DisplayTime)) : FVector(Run.Player, 0));
	Airframe->SetRelativeRotation(bBrief ? FRotator(9, -23, -17 + 4 * FMath::Sin(DisplayTime * .65f)) : FRotator(0, 0, Run.Bank));
	const bool bBlink = Run.Invincible > .05f && FMath::Fmod(Run.Invincible, .16f) > .105f;
	Airframe->SetVisibility(Run.HUD.HP > 0 && !bBlink, true);

	TSet<int32> Present;
	for (const FFlightEnemy& Foe : Run.Enemies)
	{
		Present.Add(Foe.Id);
		auto& Mount = EnemyMounts.FindOrAdd(Foe.Id);
		if (!Mount)
		{
			Mount = NewObject<USceneComponent>(this);
			Mount->SetupAttachment(RootComponent);
			AddInstanceComponent(Mount);
			Mount->RegisterComponent();
			const auto Kind = FlightArt::EnemyModel(Foe.Kind, Run.SortieNode);
			FlightArt::BuildAirframe(*this, *Mount, Kind);
		}
		Mount->SetRelativeLocation(FVector(Foe.Pos, 0));
		Mount->SetRelativeScale3D(FVector(Foe.bElite ? 1.25f : Foe.Kind == EFlightFoe::Commander ? 1.05f + .05f * Run.HUD.Sector : 1.f));
		Mount->SetRelativeRotation(FRotator(0, 180, FMath::Cos(Foe.Age * 1.4f) * 12));
	}
	for (auto It = EnemyMounts.CreateIterator(); It; ++It)
	{
		if (Present.Contains(It.Key())) continue;
		const auto AttachedParts = It.Value()->GetAttachChildren();
		for (USceneComponent* Child : AttachedParts) Child->DestroyComponent();
		It.Value()->DestroyComponent();
		It.RemoveCurrent();
	}
	FlightEffects::Draw(*Effects, Run);
}

void AFlightPawn::PlayCues()
{
	constexpr float Volume[] = {.19f, .21f, .48f, .62f, .72f, .8f};
	for (auto Cue : Run.Cues)
	{
		const int32 I = static_cast<int32>(Cue);
		if (Sounds.IsValidIndex(I) && Sounds[I])
			UGameplayStatics::PlaySound2D(this, Sounds[I], Volume[I]);
	}
	Run.Cues.Reset();
}
