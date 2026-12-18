#include "TankPawn.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/SpringArmComponent.h"
#include "Net/UnrealNetwork.h"
#include "TankGameplayMath.h"
#include "TankMovementComponent.h"
#include "DrawDebugHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CookStats.h"

ATankPawn::ATankPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	bReplicates = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(60.f);
	SetMinNetUpdateFrequency(30.f);
	AutoPossessAI = EAutoPossessAI::Disabled;
	AutoPossessPlayer = EAutoReceiveInput::Disabled;
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	CollisionRoot = CreateDefaultSubobject<UCapsuleComponent>(TEXT("CollisionRoot"));
	SetRootComponent(CollisionRoot);
	CollisionRoot->InitCapsuleSize(90.f, 100.f);
	CollisionRoot->SetCollisionProfileName(TEXT("Pawn"));
	CollisionRoot->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionRoot->SetSimulatePhysics(false);

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(CollisionRoot);
	VisualRoot->SetRelativeLocation(FVector(0.0, 0.0, -65.0));
	ChassisVisualPivot = CreateDefaultSubobject<USceneComponent>(TEXT("ChassisVisualPivot"));
	ChassisVisualPivot->SetupAttachment(VisualRoot);
	ChassisMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ChassisMesh"));
	ChassisMesh->SetupAttachment(ChassisVisualPivot);
	TurretYawPivot = CreateDefaultSubobject<USceneComponent>(TEXT("TurretYawPivot"));
	TurretYawPivot->SetupAttachment(VisualRoot);
	TurretYawPivot->SetRelativeLocation(FVector(0.0, 0.0, 40.0));
	TurretMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TurretMesh"));
	TurretMesh->SetupAttachment(TurretYawPivot);
	BarrelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BarrelMesh"));
	BarrelMesh->SetupAttachment(TurretYawPivot);
	BarrelMesh->SetRelativeLocation(FVector(70.0, 0.0, 0.0));
	for (UStaticMeshComponent* Mesh : {ChassisMesh.Get(), TurretMesh.Get(), BarrelMesh.Get()})
	{
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetSimulatePhysics(false);
		Mesh->SetCanEverAffectNavigation(false);
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(CollisionRoot);
	CameraBoom->SetUsingAbsoluteRotation(true);
	CameraBoom->SetRelativeRotation(FRotator(-60.0, 45.0, 0.0));
	CameraBoom->TargetArmLength = 1500.f;
	CameraBoom->bUsePawnControlRotation = false;
	CameraBoom->bDoCollisionTest = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 12.f;
	CameraBoom->bEnableCameraRotationLag = false;
	CameraBoom->AddTickPrerequisiteActor(this);
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->ProjectionMode = ECameraProjectionMode::Orthographic;
	FollowCamera->OrthoWidth = 2400.f;
	FollowCamera->bUsePawnControlRotation = false;

	TankMovement = CreateDefaultSubobject<UTankMovementComponent>(TEXT("TankMovement"));
	TankMovement->SetUpdatedComponent(CollisionRoot);
}

UPawnMovementComponent* ATankPawn::GetMovementComponent() const
{
	return TankMovement;
}

void ATankPawn::BeginPlay()
{
	Super::BeginPlay();
	using namespace NetworkTankArena::LocalTank;
	if (HasAuthority())
	{
		CollisionRoot->SetWorldScale3D(FVector::OneVector);
		CollisionRoot->SetWorldRotation(FRotator(0.0, NormalizeYaw(GetActorRotation().Yaw), 0.0));
		CanonicalTurretWorldYaw = ResolveTurretWorldYaw(GetActorRotation().Yaw, GetActorLocation(), FTankControlIntent{});
		SpawnLocation = GetActorTransform();
	}
	CollisionRoot->SetSimulatePhysics(false);
	CollisionRoot->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	for (UStaticMeshComponent* Mesh : {ChassisMesh.Get(), TurretMesh.Get(), BarrelMesh.Get()})
	{
		Mesh->SetSimulatePhysics(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	// Import-axis corrections belong on meshes, not the shared yaw/bob pivots.
	VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
	TurretYawPivot->SetRelativeRotation(FRotator::ZeroRotator);
	BaseVisualTransform = VisualRoot->GetRelativeTransform();
	BaseChassisTransform = ChassisVisualPivot->GetRelativeTransform();
	TankMovement->SetUpdatedComponent(CollisionRoot);
	TankMovement->InitializeGameplayPlane();
	PreviousPresentationYaw = NormalizeYaw(GetActorRotation().Yaw);
	UpdateControllerTickPrerequisite();
	ApplyPresentation(0.f);
}

void ATankPawn::SubmitControlIntent(const FTankControlIntent& Intent)
{
	if (!HasAuthority())
	{
		return;
	}
	CurrentIntent = NetworkTankArena::LocalTank::SanitizeIntent(Intent);
	ControlIntentAgeSeconds = 0.f;
}

void ATankPawn::ClearControlIntent()
{
	CurrentIntent = FTankControlIntent{};
	ControlIntentAgeSeconds = 0.f;
	TankMovement->Velocity = FVector::ZeroVector;
}

double ATankPawn::GetGameplayPlaneZ() const
{
	return TankMovement->GetGameplayPlaneZ();
}

void ATankPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (HasAuthority())
	{
		if (NetworkTankArena::LocalTank::IsValidDeltaTime(DeltaTime))
		{
			ControlIntentAgeSeconds += DeltaTime;
			if (ControlIntentAgeSeconds >= ControlIntentTimeoutSeconds)
			{
				ClearControlIntent();
			}
		}
		TankMovement->SimulateMovement(CurrentIntent, DeltaTime);
		if (NetworkTankArena::LocalTank::IsValidDeltaTime(DeltaTime))
		{
			CanonicalTurretWorldYaw = NetworkTankArena::LocalTank::ResolveTurretWorldYaw(
				CanonicalTurretWorldYaw, GetActorLocation(), CurrentIntent);
		}
		
		if (FireCooldown >= 0.f)
		{
			FireCooldown -= DeltaTime;
		}
	}
	else
	{
		if (GetLocalRole() == ROLE_SimulatedProxy)
		{
			AddActorWorldOffset(TankMovement->Velocity * DeltaTime);
		}
	}
	ApplyPresentation(DeltaTime);
}

void ATankPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ATankPawn, CanonicalTurretWorldYaw);
	DOREPLIFETIME(ATankPawn, Health);
}

void ATankPawn::OnRep_CanonicalTurretWorldYaw(float OldTurretWorldYaw)
{
	TurretSmoothYawOffset += FMath::FindDeltaAngleDegrees(CanonicalTurretWorldYaw, OldTurretWorldYaw);
	
	// Initial replication can notify before BeginPlay captures Blueprint visual offsets.
	if (HasActorBegunPlay())
	{
		ApplyPresentation(0.f);
	}
}

void ATankPawn::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	// APawn normally promotes a remote player's pawn to an autonomous proxy.
	// FRepMovement skips autonomous proxies. With no prediction, ALL client tanks
	// must be simulated proxies, including the owned tank. Ownership still belongs
	// to the controller; its Server RPC carries intent for its possessed pawn.
	SetAutonomousProxy(false);
	ClearControlIntent();
}

void ATankPawn::Restart()
{
	Super::Restart();
	ClearControlIntent();
	UpdateControllerTickPrerequisite();
}

void ATankPawn::ApplyPresentation(float DeltaTime)
{
	using namespace NetworkTankArena::LocalTank;
	if (IsValidDeltaTime(DeltaTime))
	{
		HoverPhase = FMath::Fmod(HoverPhase + 2.0 * UE_PI * NonNegativeFinite(HoverFrequencyHz) * DeltaTime, 2.0 * UE_PI);
		// Derive local banking from observed chassis motion on every machine. No intent
		// or cosmetic transforms need replication; stepped client motion is intentional.
		const float TurnRate = NonNegativeFinite(TankMovement->GetTurnRateDegreesPerSecond());
		const float ObservedTurn = TurnRate > UE_SMALL_NUMBER
			? SanitizeAxis(FMath::FindDeltaAngleDegrees(PreviousPresentationYaw, GetActorRotation().Yaw) / (DeltaTime * TurnRate)) : 0.f;
		const float TargetBank = -ObservedTurn * FMath::Min(NonNegativeFinite(MaxBankDegrees), 15.f);
		CurrentBankDegrees = FMath::FInterpTo(CurrentBankDegrees, TargetBank, DeltaTime, NonNegativeFinite(BankInterpSpeed));
		PreviousPresentationYaw = NormalizeYaw(GetActorRotation().Yaw);
		
		//Smoothing pos
		SmoothOffset *= FMath::Exp(-SmoothSpeed * DeltaTime);
		//Smoothing rot
		SmoothYawOffset *= FMath::Exp(-SmoothSpeed * DeltaTime);
		//Smooting Turret rot
		TurretSmoothYawOffset *= FMath::Exp(-SmoothSpeed * DeltaTime);
		TurretYawPivot->SetRelativeRotation(FRotator(0.0, CalculateRelativeTurretYaw(GetActorRotation().Yaw, CanonicalTurretWorldYaw) + TurretSmoothYawOffset - SmoothYawOffset, 0.0));
	}
	//Smoothing pos with bob
	const double Bob = FMath::Sin(HoverPhase) * NonNegativeFinite(HoverAmplitude);
	const FVector LocalSmoothOffset = CollisionRoot->GetComponentTransform().InverseTransformVectorNoScale(SmoothOffset);
	VisualRoot->SetRelativeLocation(BaseVisualTransform.GetLocation() + LocalSmoothOffset + FVector(0.0, 0.0, Bob));
	//Smoothing rot
	VisualRoot->SetRelativeRotation(FRotator(0.0, SmoothYawOffset, 0.0));
}

void ATankPawn::UpdateControllerTickPrerequisite()
{
	if (AController* Previous = TickController.Get())
	{
		RemoveTickPrerequisiteActor(Previous);
	}
	TickController = GetController();
	if (AController* Current = TickController.Get())
	{
		// Only controller -> pawn -> camera. Movement has no independent tick.
		AddTickPrerequisiteActor(Current);
	}
}

void ATankPawn::NotifyControllerChanged()
{
	ClearControlIntent();
	UpdateControllerTickPrerequisite();
	Super::NotifyControllerChanged();
}

void ATankPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearControlIntent();
	if (AController* Previous = TickController.Get())
	{
		RemoveTickPrerequisiteActor(Previous);
	}
	TickController.Reset();
	Super::EndPlay(EndPlayReason);
}

void ATankPawn::PostNetReceiveLocationAndRotation()
{
	//saves old location
	const FVector OldLocation = GetActorLocation();
	const float OldYaw = GetActorRotation().Yaw;
	
	//sets root to server pos
	Super::PostNetReceiveLocationAndRotation();
	
	if (GetLocalRole() != ROLE_SimulatedProxy)
	{
		return;
	}
	
	const FVector NewLocation = GetActorLocation() - OldLocation;
	//dist check
	if (NewLocation.SizeSquared() > FMath::Square(MaxSmoothDist))
	{
		//client to far away teleport to server pos
		SmoothOffset = FVector::ZeroVector;
		SmoothYawOffset = 0.f;
		return;
	}
	//setting offset
	SmoothOffset -= NewLocation;
	SmoothYawOffset -= FMath::FindDeltaAngleDegrees(OldYaw, GetActorRotation().Yaw);
}

void ATankPawn::ServerFire_Implementation()
{
	if (FireCooldown > 0.f)
	{
		return;
	}
	FireCooldown = 0.5f;
	
	const FVector Start = GetActorLocation();
	const FVector End = Start + FRotator(0.0, CanonicalTurretWorldYaw, 0.0).Vector() * 10000.f;
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Pawn, Params))
	{
		if (ATankPawn* target = Cast<ATankPawn>(Hit.GetActor()))
		{
			target->Health -= 25;
			if (target->Health <= 0)
			{
				target->Health = 100;
				target->SetActorTransform(target->SpawnLocation);
			}
			target->OnHealthChanged(target->Health);
		}
	}
	
	//DebugLine
	if (Hit.bBlockingHit)
	{
		DrawDebugLine(GetWorld(), Start, Hit.ImpactPoint, FColor::Red, false, 0.5f, 0, 5.f);
	}
	else
	{
		DrawDebugLine(GetWorld(), Start, End, FColor::Red, false, 0.5f, 0, 5.f);
	}
}

void ATankPawn::OnRep_Health()
{
	OnHealthChanged(Health);
}
