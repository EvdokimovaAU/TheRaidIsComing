#include "Searchlight.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

#include "DayNightManager.h"
#include "SearchlightZone.h"
#include "AI/EnemyAI.h"
#include "Engine/OverlapResult.h"
#include "InputCoreTypes.h"
#include "Construction/RICBuilding.h"
#include "Construction/RICBuildZone.h"
#include "EngineUtils.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/MeshComponent.h"
#include "Components/ShapeComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/EngineTypes.h"
#include "Engine/ExponentialHeightFog.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace SearchlightGeometry
{
    struct FBeam
    {
        FVector Origin;
        FVector Axis;
        double Range;
        double CosAngle;
        double SinAngle;
        double Tolerance;
    };

    bool IsIlluminated(const AActor* TargetActor, const FBeam& Beam);

    // Shape coordinates are relative to the light and divided by its range.
    // The light volume is the intersection of a circular cone and a unit sphere.
    struct FVolume
    {
        FVector Center = FVector::ZeroVector;
        FVector HalfAxes[3] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
        FVector CapsuleHalfSegment = FVector::ZeroVector;
        double Radius = 0.0;
    };

    FVector BoxSupport(const FVolume& Box, const FVector& Direction)
    {
        FVector Result = Box.Center;
        for (int32 I = 0; I < 3; ++I)
        {
            Result += Box.HalfAxes[I] *
                (FVector::DotProduct(Box.HalfAxes[I], Direction) >= 0.0 ? 1.0 : -1.0);
        }
        Result += Box.CapsuleHalfSegment *
            (FVector::DotProduct(Box.CapsuleHalfSegment, Direction) >= 0.0 ? 1.0 : -1.0);
        const double DirectionLength = Direction.Size();
        if (Box.Radius > 0.0 && DirectionLength > 1.e-15)
            Result += Direction * (Box.Radius / DirectionLength);
        return Result;
    }

    FVector LightSupport(const FVector& Direction, const FVector& Axis,
        double CosAngle, double SinAngle)
    {
        const double Length = Direction.Size();
        if (Length < 1.e-15) return FVector::ZeroVector;
        const double Axial = FVector::DotProduct(Direction, Axis);
        if (Axial >= Length * CosAngle) return Direction / Length;
        const FVector Radial = Direction - Axis * Axial;
        const double RadialLength = Radial.Size();
        if (RadialLength < 1.e-15) return FVector::ZeroVector;
        const FVector Rim = Axis * CosAngle + Radial * (SinAngle / RadialLength);
        return FVector::DotProduct(Rim, Direction) > 0.0 ? Rim : FVector::ZeroVector;
    }

    // Closest point to the origin on a simplex (up to 4 vertices).
    // Enumerate its faces and solve barycentric coordinates. Degenerate faces
    // fall back to their edges/vertices, including for flat object bounds.
    FVector ReduceSimplex(FVector* Points, int32& Count)
    {
        double BestDistance = 1.e300;
        FVector Best = Points[0];
        int32 BestIndices[4] = { 0, 0, 0, 0 };
        int32 BestCount = 1;
        for (int32 Mask = 1; Mask < (1 << Count); ++Mask)
        {
            int32 Indices[4];
            int32 N = 0;
            for (int32 I = 0; I < Count; ++I)
                if (Mask & (1 << I)) Indices[N++] = I;
            const FVector Base = Points[Indices[0]];
            FVector Edges[3];
            double Matrix[3][4] = {};
            const int32 Dim = N - 1;
            for (int32 I = 0; I < Dim; ++I) Edges[I] = Points[Indices[I + 1]] - Base;
            for (int32 I = 0; I < Dim; ++I)
            {
                for (int32 J = 0; J < Dim; ++J)
                    Matrix[I][J] = FVector::DotProduct(Edges[I], Edges[J]);
                Matrix[I][Dim] = -FVector::DotProduct(Edges[I], Base);
            }
            bool bValid = true;
            for (int32 Col = 0; Col < Dim; ++Col)
            {
                int32 Pivot = Col;
                for (int32 Row = Col + 1; Row < Dim; ++Row)
                    if (FMath::Abs(Matrix[Row][Col]) > FMath::Abs(Matrix[Pivot][Col])) Pivot = Row;
                if (FMath::Abs(Matrix[Pivot][Col]) < 1.e-20) { bValid = false; break; }
                for (int32 J = Col; J <= Dim; ++J) Swap(Matrix[Col][J], Matrix[Pivot][J]);
                const double Divisor = Matrix[Col][Col];
                for (int32 J = Col; J <= Dim; ++J) Matrix[Col][J] /= Divisor;
                for (int32 Row = 0; Row < Dim; ++Row)
                {
                    if (Row == Col) continue;
                    const double Factor = Matrix[Row][Col];
                    for (int32 J = Col; J <= Dim; ++J) Matrix[Row][J] -= Factor * Matrix[Col][J];
                }
            }
            if (!bValid) continue;
            double BaseWeight = 1.0;
            FVector Candidate = Base;
            for (int32 I = 0; I < Dim; ++I)
            {
                const double Weight = Matrix[I][Dim];
                if (Weight < 0.0) bValid = false;
                BaseWeight -= Weight;
                Candidate += Edges[I] * Weight;
            }
            if (!bValid || BaseWeight < 0.0) continue;
            const double Distance = Candidate.SizeSquared();
            if (Distance < BestDistance)
            {
                BestDistance = Distance;
                Best = Candidate;
                BestCount = N;
                for (int32 I = 0; I < N; ++I) BestIndices[I] = Indices[I];
            }
        }
        FVector Reduced[4];
        for (int32 I = 0; I < BestCount; ++I) Reduced[I] = Points[BestIndices[I]];
        Count = BestCount;
        for (int32 I = 0; I < Count; ++I) Points[I] = Reduced[I];
        return Best;
    }

    bool Intersects(const FVolume& Box, const FVector& Axis, double CosAngle,
        double SinAngle, double Tolerance)
    {
        const double AxialDistance = FVector::DotProduct(Box.Center, Axis);
        const FVector Radial = Box.Center - Axis * AxialDistance;
        const double RadialDistance = Radial.Size();
        if (RadialDistance > UE_DOUBLE_SMALL_NUMBER)
        {
            // The entire beam lies on the inner side of this tangent plane.
            const FVector Normal = Radial * (CosAngle / RadialDistance) - Axis * SinAngle;
            if (FVector::DotProduct(BoxSupport(Box, -Normal), Normal) > Tolerance)
            {
                return false;
            }
        }

        const auto Support = [&](const FVector& Direction)
            {
                return BoxSupport(Box, Direction) - LightSupport(-Direction, Axis, CosAngle, SinAngle);
            };
        FVector Points[4];
        int32 Count = 1;
        Points[0] = Support(Axis);
        FVector Closest = Points[0];
        // GJK distance query; no corner sampling, so a cone crossing a face
        // is detected even when none of the box's corners are inside it.
        for (int32 Iteration = 0; Iteration < 128; ++Iteration)
        {
            const double Distance = Closest.Size();
            if (Distance <= Tolerance) return true;
            const FVector Direction = -Closest / Distance;
            const FVector Next = Support(Direction);
            // A separating plane proves the entire box is outside.
            if (FVector::DotProduct(Next, Direction) < -Tolerance) return false;
            bool bDuplicate = false;
            for (int32 I = 0; I < Count; ++I)
                if ((Next - Points[I]).SizeSquared() < 1.e-28) bDuplicate = true;
            if (bDuplicate || Count == 4) return false;
            Points[Count++] = Next;
            Closest = ReduceSimplex(Points, Count);
        }
        return Closest.SizeSquared() <= Tolerance * Tolerance;
    }
}

static TOptional<SearchlightGeometry::FBeam> MakeSearchlightBeam(const USpotLightComponent& Light)
{
    const double Range = Light.AttenuationRadius;
    const double Radians = Light.GetClampedConeAngles().Y;
    if (!FMath::IsFinite(Range) || Range <= 0.0
        || !FMath::IsFinite(Radians) || Radians <= 0.0 || Radians >= UE_HALF_PI)
    {
        return {};
    }
    const FVector Origin = Light.GetComponentLocation();
    const FVector Axis = Light.GetForwardVector().GetSafeNormal();
    if (Origin.ContainsNaN() || Axis.ContainsNaN() || Axis.IsNearlyZero()) return {};
    return SearchlightGeometry::FBeam{Origin, Axis, Range, FMath::Cos(Radians),
        FMath::Sin(Radians), 0.01 / Range}; // Contact tolerance in normalized units.
}

ASearchlight::ASearchlight()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    TowerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TowerMesh"));
    TowerMesh->SetupAttachment(SceneRoot);

    SpotLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("SpotLight"));
    SpotLight->SetupAttachment(SceneRoot);
    SpotLight->SetMobility(EComponentMobility::Movable);
    SpotLight->SetRelativeLocation(FVector(0.0f, 0.0f, 400.0f));
    SpotLight->SetRelativeRotation(FRotator(-45.0f, 0.0f, 0.0f));
    SpotLight->SetVisibility(false);

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Beam(
        TEXT("/Game/Assets/Level/M_CapitolBeam.M_CapitolBeam"));
    CapitolBeamMaterial = Beam.Object;
}

void ASearchlight::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplySettings();
}

void ASearchlight::BeginPlay()
{
    Super::BeginPlay();
    const FString LevelName = UGameplayStatics::GetCurrentLevelName(this);
    const bool bUseInnermostRing = LevelName == TEXT("Level_2");
    bUseCapitolCoverageRing = bUseCapitolSearchlight && ZoneNumber == 1 &&
        (LevelName == TEXT("Level_1") || bUseInnermostRing || LevelName == TEXT("Level_3"));
    FVector Base = GetActorLocation();
    float BaseRadius = 130.f;
    if (bUseCapitolSearchlight)
    {
        PositionCapitolBeam(Base, BaseRadius);
        SpotLight->SetCastShadows(false);
    }
    ApplySettings();
    double FixedOutlineRadius = 0.0;
    double SweepGroundZ = Base.Z;
    if (bUseCapitolCoverageRing)
    {
        for (TActorIterator<ARICBuildZone> It(GetWorld()); It; ++It)
        {
            if (It->ZoneShape != ERICBuildZoneShape::RingSector) continue;
            const FVector Scale = It->GetActorScale3D().GetAbs();
            const double Radius = It->OuterRadius * FMath::Max(Scale.X, Scale.Y);
            // Only concentric sectors describe the build rings around the Capitol.
            if (Radius <= 0.0 || FVector::Dist2D(Base, It->GetActorLocation()) > Radius * 0.05)
                continue;
            const bool bPreferredRadius = bUseInnermostRing
                ? FixedOutlineRadius == 0.0 || Radius < FixedOutlineRadius
                : Radius > FixedOutlineRadius;
            if (!bPreferredRadius)
                continue;
            FixedOutlineRadius = Radius;
            SweepGroundZ = It->GetActorLocation().Z;
        }
        const double Height = FMath::Max(1.0, GetBeamOrigin().Z - SweepGroundZ);
        if (FixedOutlineRadius > 0.0)
        {
            SpotLight->SetAttenuationRadius(FMath::Sqrt(FMath::Square(FixedOutlineRadius) + FMath::Square(Height)));
        }
        for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
        {
            if (auto* Fog = It->GetComponent())
            {
                CapitolFog = Fog;
                bHadVolumetricFog = Fog->bEnableVolumetricFog;
                break;
            }
        }
    }
    if (UsesDirectedSweep())
        ConfigureDirectedSweep(SweepGroundZ);
    bPlayerControlled = ZoneNumber == 1;
    if (!IsValid(DayNightManager))
    {
        TActorIterator<ADayNightManager> It(GetWorld());
        if (It) DayNightManager = *It;
    }
    if (ZoneNumber == 1)
    {
        const FTransform MarkerTransform(FRotator::ZeroRotator, Base);
        auto* Marker = GetWorld()->SpawnActorDeferred<ASearchlightZone>(ASearchlightZone::StaticClass(),
            MarkerTransform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (Marker)
        {
            Marker->BaseRadius = BaseRadius;
            Marker->Number = 1;
            Marker->Light = this;
            Marker->BeamRange = SpotLight->AttenuationRadius;
            Marker->FixedOutlineRadius = FixedOutlineRadius;
            Marker->FinishSpawning(MarkerTransform);
            ZoneMarker = Marker;
        }
    }

    if (IsValid(DayNightManager))
    {
        DayNightManager->OnNightStateChanged.AddUniqueDynamic(this, &ASearchlight::HandleNightStateChanged);
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("Searchlight %s: assign DayNightManager on the level instance."), *GetName());
    }
    if (bRotateOnlyHorizontally && !bUseCapitolSearchlight && !UsesDirectedSweep())
    {
        const FRotator InitialRotation = SpotLight->GetComponentRotation();
        SpotLight->SetWorldRotation(FRotator(
            FMath::Clamp(FixedPitch, -89.0f, -1.0f), InitialRotation.Yaw, 0.0f));
    }
    RefreshActivation();
}

void ASearchlight::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (auto* Fog = CapitolFog.Get()) Fog->SetVolumetricFog(bHadVolumetricFog);
    if (IsValid(DayNightManager))
    {
        DayNightManager->OnNightStateChanged.RemoveDynamic(this, &ASearchlight::HandleNightStateChanged);
    }
    InputPlayerController.Reset();
    Super::EndPlay(EndPlayReason);
}

void ASearchlight::UpdateAimFromCursor()
{
    APlayerController* Controller = InputPlayerController.Get();
    if (!IsValid(Controller) || !Controller->IsLocalController())
    {
        Controller = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
        if (!IsValid(Controller) || !Controller->IsLocalController())
        {
            InputPlayerController.Reset();
            return;
        }
        InputPlayerController = Controller;
    }

    if (!Controller->IsInputKeyDown(EKeys::LeftShift) && !Controller->IsInputKeyDown(EKeys::RightShift))
    {
        bHasAimLocation = false;
        return;
    }

    FVector RayOrigin;
    FVector RayDirection;
    if (!Controller->DeprojectMousePositionToWorld(RayOrigin, RayDirection)
        || RayOrigin.ContainsNaN() || RayDirection.ContainsNaN()
        || FMath::Abs(RayDirection.Z) < 0.0001)
    {
        return;
    }

    const double PlaneZ = GetActorLocation().Z + AimPlaneHeightOffset;
    const double Distance = (PlaneZ - RayOrigin.Z) / RayDirection.Z;
    if (!FMath::IsFinite(Distance) || Distance < 0.0)
    {
        return;
    }
    SetAimLocation(RayOrigin + RayDirection * Distance);
}

void ASearchlight::ApplySettings()
{
    const bool bDirectedSweep = UsesDirectedSweep();
    SpotLight->SetIntensity(FMath::Max(0.0f, LightIntensity));
    SpotLight->SetLightColor(bDirectedSweep ? FLinearColor(1.0f, 0.64f, 0.33f) : LightColor);
    const float Angle = bDirectedSweep ? 22.0f : FMath::Clamp(ConeHalfAngle, 1.0f, 80.0f);
    SpotLight->SetInnerConeAngle(Angle * 0.7f);
    SpotLight->SetOuterConeAngle(Angle);
    SpotLight->SetAttenuationRadius(FMath::Max(1.0f, bUseCapitolSearchlight ? CapitolBeamRange : MaxRange));
}

bool ASearchlight::UsesDirectedSweep() const
{
    return bUseCapitolCoverageRing || (!bUseCapitolSearchlight && ZoneNumber > 1);
}

void ASearchlight::ConfigureDirectedSweep(double GroundZ)
{
    const double Height = FMath::Max(1.0, GetBeamOrigin().Z - GroundZ);
    const double SweepRadius = GetGroundCoverageRadius(GroundZ);
    if (SweepRadius > 0.0)
        FixedPitch = -FMath::RadiansToDegrees(FMath::Atan2(Height, SweepRadius * 0.36));
    FixedPitch = FMath::Clamp(FixedPitch, -89.f, -1.f);
    SpotLight->SetWorldRotation(FRotator(FixedPitch, SpotLight->GetComponentRotation().Yaw, 0.f));
    SpotLight->SetCastShadows(false);
    SpotLight->SetVolumetricScatteringIntensity(2.f);
    CreateCapitolBeamVisual(GroundZ);
}

void ASearchlight::PositionCapitolBeam(FVector& Base, float& BaseRadius)
{
    for (TActorIterator<ARICBuilding> Building(GetWorld()); Building; ++Building)
    {
        if (Building->BuildingType == ERICBuildingType::Capitol && Building->BuildingMesh)
        {
            const FBoxSphereBounds Bounds = Building->BuildingMesh->Bounds;
            Base = Bounds.Origin - FVector(0, 0, Bounds.BoxExtent.Z);
            BaseRadius = FMath::Max(130.f, float(Bounds.BoxExtent.Size2D()) * 1.25f);
            const FName LampSocket(TEXT("SearchlightOrigin"));
            FVector Lamp = Building->BuildingMesh->GetSocketLocation(LampSocket);
            if (!Building->BuildingMesh->DoesSocketExist(LampSocket))
            {
                Lamp = Bounds.Origin + FVector(0, 0, Bounds.BoxExtent.Z);
                TInlineComponentArray<UStaticMeshComponent*> Meshes(*Building);
                for (const auto* Mesh : Meshes)
                {
                    if (!IsValid(Mesh) || !Mesh->GetStaticMesh() || !Mesh->IsVisible()) continue;
                    const double Top = Mesh->Bounds.GetBox().Max.Z;
                    if (Top > Lamp.Z)
                        Lamp = FVector(Mesh->Bounds.Origin.X, Mesh->Bounds.Origin.Y, Top);
                }
                Lamp.Z += 4.0;
            }
            SpotLight->SetWorldLocation(Lamp);
            Base.X = Lamp.X;
            Base.Y = Lamp.Y;
            CapitolMinPitch = -FMath::RadiansToDegrees(FMath::Atan2(
                FMath::Max(1.0, Lamp.Z - Base.Z), FMath::Max(1.0, Bounds.BoxExtent.Size2D())));
            FRotator Rotation = SpotLight->GetComponentRotation();
            Rotation.Pitch = FMath::Clamp<double>(Rotation.Pitch, CapitolMinPitch, 0.0);
            SpotLight->SetWorldRotation(Rotation);
            return;
        }
    }
}
FVector ASearchlight::GetBeamOrigin() const
{
    return SpotLight->GetComponentLocation();
}

double ASearchlight::GetGroundCoverageRadius(double GroundZ) const
{
    const double Height = GetBeamOrigin().Z - GroundZ;
    const double Range = SpotLight->AttenuationRadius;
    if (Height <= 0.0 || Height >= Range) return 0.0;
    return FMath::Sqrt(Range * Range - Height * Height);
}

bool ASearchlight::IsLightActive() const
{
    return IsValid(DayNightManager)
        && DayNightManager->IsNight() && IsValid(SpotLight)
        && SpotLight->IsVisible() && SpotLight->Intensity > 0.0f;
}

void ASearchlight::RefreshActivation()
{
    const bool bEnable = IsValid(DayNightManager)
        && DayNightManager->IsNight() && LightIntensity > 0.0f;
    SpotLight->SetVisibility(bEnable);
    if (CapitolBeamVisual) CapitolBeamVisual->SetVisibility(bEnable);
    if (!bEnable)
        if (auto* Marker = ZoneMarker.Get()) Marker->SetAimOutlineVisible(false);
    if (auto* Fog = CapitolFog.Get()) Fog->SetVolumetricFog(bEnable || bHadVolumetricFog);
    SetActorTickEnabled(bEnable);
}

void ASearchlight::SetActivationRequested(bool bRequested)
{
    // Compatibility with existing Blueprint/C++ callers: manual requests no
    // longer override automatic night activation.
    (void)bRequested;
    RefreshActivation();
}

void ASearchlight::HandleNightStateChanged(bool bNight)
{
    RefreshActivation();
}

void ASearchlight::SetAimLocation(FVector WorldLocation)
{
    if (!WorldLocation.ContainsNaN())
    {
        AimLocation = WorldLocation;
        bHasAimLocation = true;
    }
}

void ASearchlight::SetPlayerControl(bool bSelected)
{
    bPlayerControlled = bSelected;
    bHasAimLocation = false;
    if (!bSelected)
        if (auto* Marker = ZoneMarker.Get()) Marker->SetAimOutlineVisible(false);
}

void ASearchlight::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!IsLightActive())
    {
        RefreshActivation();
        return;
    }
    const FQuat PreviousRotation = SpotLight->GetComponentQuat();
    UpdateBeamRotation(DeltaSeconds);
    if (auto* Marker = ZoneMarker.Get())
        Marker->SetAimOutlineVisible(bPlayerControlled &&
            PreviousRotation.AngularDistance(SpotLight->GetComponentQuat()) > FMath::DegreesToRadians(0.02));
    FaceBeamToCamera();
    RevealEnemiesInBeam();
}

void ASearchlight::CreateCapitolBeamVisual(double GroundZ)
{
    if (!CapitolBeamMaterial) return;
    const double Downward = -SpotLight->GetForwardVector().Z;
    const double Height = GetBeamOrigin().Z - GroundZ;
    if (Downward <= UE_SMALL_NUMBER || Height <= 0.0) return;

    const double Length = FMath::Min(double(SpotLight->AttenuationRadius), Height / Downward);
    const double Spread = FMath::Tan(SpotLight->GetClampedConeAngles().Y) * 0.65;
    constexpr double LengthSamples[] = {0.0, 0.04, 0.16, 0.50, 0.82, 1.0};
    constexpr float LengthOpacity[] = {0.80f, 0.73f, 0.50f, 0.28f, 0.12f, 0.f};
    constexpr double WidthSamples[] = {-1.0, -0.6, 0.0, 0.6, 1.0};
    constexpr float WidthOpacity[] = {0.f, 0.24f, 1.f, 0.24f, 0.f};

    TArray<FVector> Vertices;
    TArray<int32> Triangles;
    TArray<FLinearColor> Colors;
    const FLinearColor BeamTint = SpotLight->GetLightColor();
    const int32 Columns = UE_ARRAY_COUNT(WidthSamples);
    for (int32 Row = 0; Row < UE_ARRAY_COUNT(LengthSamples); ++Row)
    {
        const double Distance = Length * LengthSamples[Row];
        const double HalfWidth = 6.0 + Distance * Spread;
        for (int32 Column = 0; Column < Columns; ++Column)
        {
            Vertices.Add(FVector(Distance, HalfWidth * WidthSamples[Column], 0.0));
            FLinearColor Color = BeamTint;
            Color.A = LengthOpacity[Row] * WidthOpacity[Column];
            Colors.Add(Color);
            if (Row == 0 || Column == 0) continue;
            const int32 Corner = Vertices.Num() - 1;
            Triangles.Append({Corner - Columns - 1, Corner - Columns, Corner,
                Corner - Columns - 1, Corner, Corner - 1});
        }
    }

    CapitolBeamVisual = NewObject<UProceduralMeshComponent>(this, TEXT("CapitolBeamVisual"));
    AddInstanceComponent(CapitolBeamVisual);
    CapitolBeamVisual->SetupAttachment(SpotLight);
    CapitolBeamVisual->SetAbsolute(false, false, true);
    CapitolBeamVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CapitolBeamVisual->SetCanEverAffectNavigation(false);
    CapitolBeamVisual->SetCastShadow(false);
    CapitolBeamVisual->SetVisibility(false);
    CapitolBeamVisual->SetMaterial(0, CapitolBeamMaterial);
    CapitolBeamVisual->CreateMeshSection_LinearColor(0, Vertices, Triangles, {}, {}, Colors, {}, false, false);
    CapitolBeamVisual->RegisterComponent();
}

void ASearchlight::FaceBeamToCamera()
{
    if (!CapitolBeamVisual) return;
    const auto* Controller = GetWorld()->GetFirstPlayerController();
    if (!Controller) return;
    FVector EyePosition;
    FRotator EyeRotation;
    Controller->GetPlayerViewPoint(EyePosition, EyeRotation);
    const FVector LocalEye = SpotLight->GetComponentTransform().InverseTransformPositionNoScale(EyePosition);
    if (FMath::Square(LocalEye.Y) + FMath::Square(LocalEye.Z) <= UE_SMALL_NUMBER) return;
    const double Roll = FMath::Atan2(-LocalEye.Y, LocalEye.Z);
    CapitolBeamVisual->SetRelativeRotation(FQuat(FVector::ForwardVector, Roll));
}

void ASearchlight::RevealEnemiesInBeam()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(RIC_RevealEnemiesInBeam);

    if (!IsLightActive() || !SpotLight->bAffectsWorld) return;

    const float Range = SpotLight->AttenuationRadius;
    if (!FMath::IsFinite(Range) || Range <= 0.f) return;

    TArray<FOverlapResult> Hits;
    GetWorld()->OverlapMultiByObjectType(Hits, SpotLight->GetComponentLocation(), FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Range));
    TOptional<SearchlightGeometry::FBeam> Beam;
    TSet<AEnemyAI*, DefaultKeyFuncs<AEnemyAI*>, TInlineSetAllocator<16>> CheckedEnemies;
    for (const FOverlapResult& Hit : Hits)
    {
        auto* Enemy = Cast<AEnemyAI>(Hit.GetActor());
        if (!IsValid(Enemy) || Enemy->bRevealedBySearchlight || !Enemy->IsAlive()) continue;
        bool bAlreadyChecked;
        CheckedEnemies.Add(Enemy, &bAlreadyChecked);
        if (bAlreadyChecked) continue;
        if (!Beam.IsSet())
        {
            Beam = MakeSearchlightBeam(*SpotLight);
            if (!Beam.IsSet()) return;
        }
        if (SearchlightGeometry::IsIlluminated(Enemy, Beam.GetValue()))
            Enemy->bRevealedBySearchlight = true;
    }
}

void ASearchlight::UpdateBeamRotation(float DeltaSeconds)
{
    // Shift changes the aim without changing the light state.
    if (!bPlayerControlled) return;
    if (bFollowMouseCursor)
    {
        UpdateAimFromCursor();
    }
    if (!bHasAimLocation)
    {
        return;
    }
    const FVector Direction = AimLocation - SpotLight->GetComponentLocation();
    FRotator CurrentRotation = SpotLight->GetComponentRotation();
    FRotator TargetRotation = CurrentRotation;
    if (UsesDirectedSweep() || (bRotateOnlyHorizontally && !bUseCapitolSearchlight))
    {
        // Near the tower center the cursor has no stable azimuth: retain yaw.
        if (Direction.SizeSquared2D() > 1.0)
        {
            TargetRotation.Yaw = FMath::RadiansToDegrees(
                FMath::Atan2(Direction.Y, Direction.X));
        }
        TargetRotation.Pitch = FMath::Clamp(FixedPitch, -89.0f, -1.0f);
        TargetRotation.Roll = 0.0f;
        CurrentRotation.Pitch = TargetRotation.Pitch;
        CurrentRotation.Roll = 0.0f;
    }
    else
    {
        if (Direction.IsNearlyZero()) return;
        TargetRotation = Direction.Rotation();
    }
    if (bUseCapitolSearchlight && !bUseCapitolCoverageRing)
    {
        TargetRotation.Pitch = FMath::Clamp<double>(TargetRotation.Pitch, CapitolMinPitch, 0.0);
        if (Direction.SizeSquared2D() <= 1.0) TargetRotation.Yaw = CurrentRotation.Yaw;
        SpotLight->SetWorldRotation(FMath::RInterpTo(CurrentRotation, TargetRotation, DeltaSeconds, 18.0f));
        return;
    }
    SpotLight->SetWorldRotation(FMath::RInterpConstantTo(
        CurrentRotation, TargetRotation, DeltaSeconds,
        FMath::Max(1.0f, RotationSpeed)));
}


bool ASearchlight::IsActorIlluminated(const AActor* TargetActor) const
{
    if (!IsLightActive() || !SpotLight->bAffectsWorld || TargetActor == this)
    {
        return false;
    }

    const auto Beam = MakeSearchlightBeam(*SpotLight);
    return Beam.IsSet() && SearchlightGeometry::IsIlluminated(TargetActor, Beam.GetValue());
}

bool SearchlightGeometry::IsIlluminated(const AActor* TargetActor, const FBeam& Beam)
{
    if (!IsValid(TargetActor) || TargetActor->IsActorBeingDestroyed()) return false;

    const auto& [Origin, Axis, Range, CosAngle, SinAngle, Tolerance] = Beam;
    TInlineComponentArray<UPrimitiveComponent*> Components;
    TargetActor->GetComponents(Components);
    static const FName IgnoreTag(TEXT("IgnoreSearchlight"));
    static const FName VolumeTag(TEXT("SearchlightVolume"));
    bool bHasExplicitVolumes = false;
    for (const UPrimitiveComponent* Component : Components)
    {
        if (IsValid(Component) && Component->IsRegistered()
            && Component->ComponentHasTag(VolumeTag)
            && !Component->ComponentHasTag(IgnoreTag))
        {
            bHasExplicitVolumes = true;
            break;
        }
    }
    for (const UPrimitiveComponent* Component : Components)
    {
        if (!IsValid(Component) || !Component->IsRegistered()
            || Component->ComponentHasTag(IgnoreTag)) continue;
        const bool bExplicitVolume = Component->ComponentHasTag(VolumeTag);
        if (bHasExplicitVolumes && !bExplicitVolume) continue;
        const FTransform Transform = Component->GetComponentTransform();
        if (Transform.ContainsNaN()) continue;

        SearchlightGeometry::FVolume Box;
        Box.Center = (Component->GetComponentLocation() - Origin) / Range;
        const UShapeComponent* Shape = Cast<UShapeComponent>(Component);
        if (Shape)
        {
            // Explicit test volumes may have NoCollision: the geometry query
            // needs neither physics nor overlaps, and must not block gameplay.
            if (!bExplicitVolume && !Shape->IsCollisionEnabled()) continue;
            if (const UBoxComponent* BoxComponent = Cast<UBoxComponent>(Shape))
            {
                const FVector Extent = BoxComponent->GetScaledBoxExtent();
                if (Extent.ContainsNaN() || Extent.GetMin() < 0.0 || Extent.IsNearlyZero()) continue;
                const FQuat Rotation = Transform.GetRotation();
                Box.HalfAxes[0] = Rotation.RotateVector(FVector(Extent.X, 0.0, 0.0)) / Range;
                Box.HalfAxes[1] = Rotation.RotateVector(FVector(0.0, Extent.Y, 0.0)) / Range;
                Box.HalfAxes[2] = Rotation.RotateVector(FVector(0.0, 0.0, Extent.Z)) / Range;
            }
            else if (const USphereComponent* Sphere = Cast<USphereComponent>(Shape))
            {
                const double Radius = Sphere->GetScaledSphereRadius();
                if (!FMath::IsFinite(Radius) || Radius <= 0.0) continue;
                Box.Radius = Radius / Range;
            }
            else if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Shape))
            {
                float Radius = 0.0f;
                float HalfHeight = 0.0f;
                Capsule->GetScaledCapsuleSize(Radius, HalfHeight);
                if (!FMath::IsFinite(Radius) || !FMath::IsFinite(HalfHeight)
                    || Radius <= 0.0f || HalfHeight < Radius) continue;
                Box.Radius = Radius / Range;
                Box.CapsuleHalfSegment = Capsule->GetUpVector() * ((HalfHeight - Radius) / Range);
            }
            else
            {
                continue;
            }
        }
        else
        {
            // Explicit volumes must be Box/Sphere/Capsule components.
            // Do not silently use mesh bounds in explicit-volume mode.
            if (bHasExplicitVolumes || !Cast<UMeshComponent>(Component)) continue;
            const FBoxSphereBounds LocalBounds = Component->CalcBounds(FTransform::Identity);
            const FVector Extent = LocalBounds.BoxExtent;
            if (LocalBounds.Origin.ContainsNaN() || Extent.ContainsNaN()
                || Extent.GetMin() < 0.0 || Extent.IsNearlyZero()) continue;
            Box.Center = (Transform.TransformPosition(LocalBounds.Origin) - Origin) / Range;
            Box.HalfAxes[0] = Transform.TransformVector(FVector(Extent.X, 0.0, 0.0)) / Range;
            Box.HalfAxes[1] = Transform.TransformVector(FVector(0.0, Extent.Y, 0.0)) / Range;
            Box.HalfAxes[2] = Transform.TransformVector(FVector(0.0, 0.0, Extent.Z)) / Range;
        }
        if (Box.Center.ContainsNaN() || Box.HalfAxes[0].ContainsNaN()
            || Box.HalfAxes[1].ContainsNaN() || Box.HalfAxes[2].ContainsNaN()
            || Box.CapsuleHalfSegment.ContainsNaN() || !FMath::IsFinite(Box.Radius)) continue;

        // A bounding sphere gives a conservative rejection before the exact shape test.
        const double BoundingRadius = Box.Radius + Box.CapsuleHalfSegment.Size() +
            Box.HalfAxes[0].Size() + Box.HalfAxes[1].Size() + Box.HalfAxes[2].Size() + Tolerance;
        const double AxialDistance = FVector::DotProduct(Box.Center, Axis);
        if (AxialDistance < -BoundingRadius || Box.Center.SizeSquared() > FMath::Square(1.0 + BoundingRadius))
            continue;
        const double RadialDistance = (Box.Center - Axis * AxialDistance).Size();
        if (RadialDistance * CosAngle - AxialDistance * SinAngle > BoundingRadius) continue;

        if (SearchlightGeometry::Intersects(Box, Axis, CosAngle, SinAngle, Tolerance)) return true;
    }
    return false;
}
