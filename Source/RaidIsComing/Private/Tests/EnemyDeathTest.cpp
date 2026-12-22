#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AI/EnemyAI.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyDeathTest, "RaidIsComing.AI.EnemyDeath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEnemyDeathTest::RunTest(const FString& Parameters)
{
    UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
    if (!TestNotNull(TEXT("Test world"), World)) return false;

    const TCHAR* Classes[] = {
        TEXT("/Game/Blueprints/AI/BP_EnemySwordsmanAI.BP_EnemySwordsmanAI_C"),
        TEXT("/Game/Blueprints/AI/BP_EnemyMage.BP_EnemyMage_C"),
        TEXT("/Game/Blueprints/AI/BP_EnemyTorchbearer.BP_EnemyTorchbearer_C")
    };

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Classes); ++Index)
    {
        UClass* EnemyClass = LoadClass<AEnemyAI>(nullptr, Classes[Index]);
        if (!TestNotNull(Classes[Index], EnemyClass)) continue;

        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AEnemyAI* Enemy = World->SpawnActor<AEnemyAI>(
            EnemyClass, FVector(Index * 500.f, 0.f, 200.f), FRotator::ZeroRotator, Spawn);
        if (!TestNotNull(TEXT("Enemy spawned"), Enemy)) continue;

        Enemy->bAutoStartMovement = false;
        Enemy->KillReward = 0;
        Enemy->DeathDestroyDelay = 0.1f;
        Enemy->DispatchBeginPlay();
        Enemy->ReceiveDamage(Enemy->CurrentHP);

        TestFalse(TEXT("Lethal damage removes the enemy from combat"), Enemy->IsAlive());
        TestEqual(TEXT("Corpse cannot block living characters"),
            Enemy->GetCapsuleComponent()->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
        TestTrue(TEXT("Character movement is disabled"), Enemy->GetCharacterMovement()->MovementMode == MOVE_None);

        USkeletalMeshComponent* Mesh = Enemy->GetMesh();
        TestTrue(TEXT("Corpse mesh remains visible"), Mesh->IsVisible() && !Enemy->IsHidden());
        const float LifeSpan = Enemy->GetLifeSpan();
        TestTrue(TEXT("Corpse has a finite presentation window"), LifeSpan > 0.5f);
        if (Index < 2)
        {
            UAnimSingleNodeInstance* Player = Mesh->GetSingleNodeInstance();
            if (TestNotNull(TEXT("Death clip player"), Player))
            {
                TestTrue(TEXT("Death clip starts and plays once"), Player->IsPlaying() && !Player->IsLooping());
                TestTrue(TEXT("Death clip can finish before cleanup"), LifeSpan > Player->GetLength());
            }
        }
        else
        {
            TestTrue(TEXT("Torchbearer simulates physics on death"), Mesh->IsSimulatingPhysics());
            TestEqual(TEXT("Torchbearer corpse is excluded from queries"),
                Mesh->GetCollisionEnabled(), ECollisionEnabled::PhysicsOnly);
        }

        Enemy->ReceiveDamage(100.f);
        TestEqual(TEXT("Repeated damage does not restart the presentation"), Enemy->GetLifeSpan(), LifeSpan);
        Enemy->Destroy();
    }
    return true;
}

#endif
