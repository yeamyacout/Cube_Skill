#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_LightningAnchorActor.generated.h"

class UNiagaraComponent;
class USceneComponent;
class UStaticMeshComponent;

/**
 * 雷电敌人据点锚。
 * 关卡里手动摆放；AI 之后用本类查找并瞬移到 GetStandLocation()。
 * 本体默认无碰撞，不挡玩家。
 */
UCLASS()
class CUBE_SKILL_API ACS_LightningAnchorActor : public AActor
{
	GENERATED_BODY()

public:
	ACS_LightningAnchorActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** 敌人站立/瞬移目标点（世界坐标）。 */
	UFUNCTION(BlueprintPure, Category = "CS|LightningAnchor")
	FVector GetStandLocation() const;

	UFUNCTION(BlueprintPure, Category = "CS|LightningAnchor")
	int32 GetAnchorIndex() const { return AnchorIndex; }

	UFUNCTION(BlueprintPure, Category = "CS|LightningAnchor")
	bool IsAnchorEnabled() const { return bAnchorEnabled; }

	/**
	 * 收集当前关卡内所有启用的雷锚，按 AnchorIndex 升序。
	 * 同 Index 时保持稳定顺序不保证，建议关卡里 Index 不要重复。
	 */
	UFUNCTION(BlueprintCallable, Category = "CS|LightningAnchor", meta = (WorldContext = "WorldContextObject"))
	static void GetEnabledAnchors(const UObject* WorldContextObject, TArray<ACS_LightningAnchorActor*>& OutAnchors);

protected:
	void ApplyVisualScale();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|LightningAnchor")
	TObjectPtr<USceneComponent> AnchorRoot;

	/** 编辑器/运行时可见标记；默认引擎圆柱，蓝图可换。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|LightningAnchor")
	TObjectPtr<UStaticMeshComponent> AnchorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|LightningAnchor|FX")
	TObjectPtr<UNiagaraComponent> AnchorFX;

	/**
	 * 关卡编号，供 AI 排序/调试。
	 * 建议从 0 起唯一；瞬移选锚时会按此排序。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|LightningAnchor", meta = (ClampMin = "0"))
	int32 AnchorIndex = 0;

	/** false 时仍显示，但不参与 GetEnabledAnchors。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|LightningAnchor")
	bool bAnchorEnabled = true;

	/**
	 * 相对 Actor 原点的站立高度偏移（cm）。
	 * 锚点若贴地，可略抬一点避免角色埋进地面。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|LightningAnchor", meta = (Units = "cm"))
	FVector StandLocationOffset = FVector(0.f, 0.f, 0.f);

	/**
	 * AnchorMesh 相对缩放（XYZ 各自可调，不再写死 Z=XY*2）。
	 * 改大小请调这个；OnConstruction / BeginPlay 会套到 Mesh 上。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|LightningAnchor|Visual", meta = (ClampMin = "0.01"))
	FVector MeshScale = FVector(0.35f, 0.35f, 0.7f);

	/** 运行时是否隐藏 Mesh（只留 Niagara 时用）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|LightningAnchor|Visual")
	bool bHideMeshInGame = false;
};
