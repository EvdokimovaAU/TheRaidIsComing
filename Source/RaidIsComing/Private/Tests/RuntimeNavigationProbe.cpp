#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Construction/RICBuilding.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"

namespace
{
    void ProbeRuntimeNavigation(const TArray<FString>& Args, UWorld* World)
    {
        if (!World || !World->IsGameWorld() || Args.IsEmpty()) return;

        static const FName ProbeBarrierTag(TEXT("RICNavigationProbe"));
        if (Args[0] == TEXT("describe"))
        {
            const auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
            const auto* Recast = Nav ? Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance()) : nullptr;
            if (Recast)
            {
                UE_LOG(LogTemp, Display, TEXT("RIC_NAV_PROBE mode=%d jobs=%d"),
                    static_cast<int32>(Recast->GetRuntimeGenerationMode()),
                    Recast->GetMaxSimultaneousTileGenerationJobsCount());
            }
        }
        else if (Args[0] == TEXT("spawn") && Args.Num() == 5)
        {
            UClass* BarrierClass = LoadClass<ARICBuilding>(nullptr,
                TEXT("/Game/Blueprints/Buildings/BP_Barrier.BP_Barrier_C"));
            if (!BarrierClass) return;

            const FVector Location(FCString::Atod(*Args[1]), FCString::Atod(*Args[2]), FCString::Atod(*Args[3]));
            const FRotator Rotation(0, FCString::Atod(*Args[4]), 0);
            FActorSpawnParameters Parameters;
            Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            if (auto* Barrier = World->SpawnActor<ARICBuilding>(BarrierClass, Location, Rotation, Parameters))
            {
                Barrier->Tags.Add(ProbeBarrierTag);
                if (const auto* Modifier = Barrier->FindComponentByClass<UBoxComponent>())
                {
                    const FVector Center = Modifier->GetComponentLocation();
                    const double Floor = Center.Z - Modifier->GetScaledBoxExtent().Z;
                    Barrier->SetActorLocation(Barrier->GetActorLocation() + Location - FVector(Center.X, Center.Y, Floor));
                    UE_LOG(LogTemp, Display, TEXT("RIC_NAV_PROBE obstacle center=%s extent=%s"),
                        *Modifier->GetComponentLocation().ToString(), *Modifier->GetScaledBoxExtent().ToString());
                }
            }
        }
        else if (Args[0] == TEXT("destroy"))
        {
            for (TActorIterator<ARICBuilding> It(World); It; ++It)
            {
                if (It->ActorHasTag(ProbeBarrierTag))
                {
                    It->Destroy();
                    return;
                }
            }
        }
    }

    FAutoConsoleCommandWithWorldAndArgs RuntimeNavigationProbe(
        TEXT("ric.ProbeRuntimeNavigation"), TEXT("Inspect runtime NavMesh and spawn/remove a test barrier."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ProbeRuntimeNavigation));
}

#endif
