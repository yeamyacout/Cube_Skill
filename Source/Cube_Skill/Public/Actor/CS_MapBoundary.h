// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CS_MapBoundary.generated.h"

class UBoxComponent;
class USphereComponent;

/**
 * 地图边界墙 / 隐形地板
 *
 * 一个不可见的碰撞体，用来挡住指定对象。
 * 两种常见用法：
 *   · 边界墙：挡住玩家，防止跑出地图
 *   · 坑陷阱的隐形盖板：挡住 Boss（让它踩得住），玩家照样掉下去
 */

UCLASS()
class CUBE_SKILL_API ACS_MapBoundary : public AActor
{
	GENERATED_BODY()

public:
	ACS_MapBoundary();

protected:
	virtual void BeginPlay() override;

	/** 阻挡用的盒体（不可见，只做碰撞） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|MapBoundary")
	TObjectPtr<UBoxComponent> BlockVolume;

	/** 圆形模式的球体（不可见，只做碰撞）。bUseSphere 开启时使用 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CS|MapBoundary")
	TObjectPtr<USphereComponent> BlockSphere;

	/** 盒体半尺寸（cm）。默认 20x500x300，改宽高就能围出不同形状的边界 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MapBoundary",
		meta = (Units = "cm"))
	FVector BlockExtent = FVector(20.f, 500.f, 300.f);

	/**
	 * 是否用圆形（球体）
	 *
	 * 开启后改用球体碰撞，半径取 BlockExtent 的 Z 值。
	 * 圆坑用圆形盖板比方形贴合得多——方盒四角会凸到坑外，
	 * 挡住本来该让玩家掉下去的位置。
	 *
	 * 注意：球体是三轴等半径的。想要"扁平圆盘"效果，
	 * 把这个值调到坑的半径，然后把 Z 轴缩放手动调小即可。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MapBoundary")
	bool bUseSphere = false;

	/**
	 * 是否也挡住玩家
	 *
	 * 关闭（默认）：只挡敌人，玩家可以直接穿过去。
	 *   用在坑陷阱上——Boss 踩得住，玩家掉得下去。
	 * 开启：玩家和敌人都会被挡住。
	 *   用在普通边界墙上——防止玩家走出地图。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MapBoundary")
	bool bBlockAllPawns = false;

	/**
	 * 是否影响导航网格
	 *
	 * 关闭（默认）：导航网格会照常铺过这块区域。
	 *   坑陷阱必须关掉，否则 WorldStatic 阻挡物会切掉脚下的 NavMesh，
	 *   Boss 站上来后 AI 就僵住不动了。
	 * 开启：这块区域对 AI 变成"不可通行"，敌人会绕开它。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MapBoundary")
	bool bAffectNavigation = false;

	/** 在视口里画出墙的实际位置（红色框），调整尺寸时用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CS|MapBoundary|Debug")
	bool bShowDebugShape = true;

	virtual void Tick(float DeltaSeconds) override;
};
