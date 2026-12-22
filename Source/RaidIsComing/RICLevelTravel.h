#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RICLevelTravel.generated.h"

class APlayerController;

UCLASS()
class URICCampaignProgress : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    void CompleteLevel(const FString& MapName);
    FName GetResumeMap() const;

private:
    int32 HighestUnlockedLevel = 1;
};

namespace RICLevelTravel
{
    void RestartCurrentLevel(APlayerController* Controller);
    void OpenLevel(APlayerController* Controller, FName MapPackage);
    void OpenMainMenu(APlayerController* Controller);
}
