#include "Level/RVLevelGenerator.h"

#include "Level/RVRoomLibrary.h"
#include "RogueVania.h"

uint32 FRVLevelLayout::HashLayout() const
{
	// FNV-1a，只吃「房间块 + 原点」，够用来判断两次生成是否一致。
	uint32 Hash = 2166136261u;
	auto Mix = [&Hash](uint32 Value)
	{
		Hash ^= Value;
		Hash *= 16777619u;
	};
	for (const FRVRoomPlacement& Room : Rooms)
	{
		Mix(static_cast<uint32>(Room.ChunkIndex));
		Mix(static_cast<uint32>(Room.Origin.X + 100000));
		Mix(static_cast<uint32>(Room.Origin.Y + 100000));
	}
	return Hash;
}

namespace RVLevelGenerator
{
	FRVLevelLayout Generate(int32 Seed, int32 RoomCount)
	{
		FRVLevelLayout Layout;
		Layout.Seed = Seed;
		RoomCount = FMath::Max(2, RoomCount);

		const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();
		TArray<int32> Starts;
		TArray<int32> Straights;
		TArray<int32> Ends;
		RVRoomLibrary::CollectByTag(TEXT("start"), Starts);
		RVRoomLibrary::CollectByTag(TEXT("straight"), Straights);
		RVRoomLibrary::CollectByTag(TEXT("end"), Ends);

		if (Starts.Num() == 0 || Straights.Num() == 0 || Ends.Num() == 0)
		{
			UE_LOG(LogRV, Error, TEXT("[RV] room library missing start/straight/end tag"));
			return Layout;
		}

		FRandomStream Rng(Seed);
		int32 CursorX = 0;
		int32 CursorZ = 1;     // 上一间「右门洞底」的世界格 Z
		bool bFirst = true;

		for (int32 i = 0; i < RoomCount; ++i)
		{
			int32 ChunkIndex = 0;
			if (i == 0)
			{
				ChunkIndex = Starts[Rng.RandRange(0, Starts.Num() - 1)];
			}
			else if (i == RoomCount - 1)
			{
				ChunkIndex = Ends[Rng.RandRange(0, Ends.Num() - 1)];
			}
			else
			{
				ChunkIndex = Straights[Rng.RandRange(0, Straights.Num() - 1)];
			}

			const FRVRoomChunk& Chunk = Library[ChunkIndex];
			FIntPoint Origin = FIntPoint::ZeroValue;

			if (bFirst)
			{
				Origin = FIntPoint(0, 0);
				bFirst = false;
			}
			else
			{
				FRVDoorway LeftDoor;
				if (!Chunk.FindDoor(ERVDoorSide::Left, LeftDoor))
				{
					UE_LOG(LogRV, Warning, TEXT("[RV] chunk %s has no left door, skipped"),
						*Chunk.Id.ToString());
					continue;
				}
				Origin.X = CursorX;
				// 对齐的关键：让本块的左门正好落在上一块右门的世界高度上。
				Origin.Y = CursorZ - LeftDoor.Y;
			}

			FRVRoomPlacement Placement;
			Placement.ChunkIndex = ChunkIndex;
			Placement.Origin = Origin;
			Layout.Rooms.Add(Placement);

			FRVDoorway RightDoor;
			if (Chunk.FindDoor(ERVDoorSide::Right, RightDoor))
			{
				CursorZ = Origin.Y + RightDoor.Y;
				CursorX = Origin.X + Chunk.Width;
			}
			else
			{
				// 没有右门 = 终点，必须收尾
				break;
			}
		}

		if (Layout.Rooms.Num() == 0)
		{
			return Layout;
		}

		// 包围盒
		const FRVRoomPlacement& First = Layout.Rooms[0];
		const FRVRoomChunk& FirstChunk = Library[First.ChunkIndex];
		Layout.Min = First.Origin;
		Layout.Max = First.Origin + FIntPoint(FirstChunk.Width, FirstChunk.Height);
		for (const FRVRoomPlacement& Room : Layout.Rooms)
		{
			const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];
			Layout.Min.X = FMath::Min(Layout.Min.X, Room.Origin.X);
			Layout.Min.Y = FMath::Min(Layout.Min.Y, Room.Origin.Y);
			Layout.Max.X = FMath::Max(Layout.Max.X, Room.Origin.X + Chunk.Width);
			Layout.Max.Y = FMath::Max(Layout.Max.Y, Room.Origin.Y + Chunk.Height);
		}

		// 出生点：起点房从左往右第 2 格，站在地板上（胶囊中心比脚底高 100）
		Layout.PlayerStart = FVector(
			(First.Origin.X + 2) * RV_CELL_SIZE,
			0.0f,
			(First.Origin.Y + 1) * RV_CELL_SIZE + 100.0f);

		return Layout;
	}

	bool Validate(const FRVLevelLayout& Layout, FString& OutError)
	{
		OutError.Reset();

		if (Layout.Rooms.Num() < 2)
		{
			OutError = FString::Printf(TEXT("only %d rooms"), Layout.Rooms.Num());
			return false;
		}

		const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();

		for (int32 i = 0; i < Layout.Rooms.Num(); ++i)
		{
			const FRVRoomPlacement& Room = Layout.Rooms[i];
			if (!Library.IsValidIndex(Room.ChunkIndex))
			{
				OutError = FString::Printf(TEXT("room %d has bad chunk index"), i);
				return false;
			}
			const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];

			if (i + 1 >= Layout.Rooms.Num())
			{
				continue;
			}

			const FRVRoomPlacement& Next = Layout.Rooms[i + 1];
			const FRVRoomChunk& NextChunk = Library[Next.ChunkIndex];

			FRVDoorway RightDoor;
			FRVDoorway LeftDoor;
			if (!Chunk.FindDoor(ERVDoorSide::Right, RightDoor))
			{
				OutError = FString::Printf(TEXT("room %d (%s) has no right door but is not last"),
					i, *Chunk.Id.ToString());
				return false;
			}
			if (!NextChunk.FindDoor(ERVDoorSide::Left, LeftDoor))
			{
				OutError = FString::Printf(TEXT("room %d (%s) has no left door"),
					i + 1, *NextChunk.Id.ToString());
				return false;
			}

			// 无缝：下一块的左边缘必须正好贴住上一块的右边缘
			if (Room.Origin.X + Chunk.Width != Next.Origin.X)
			{
				OutError = FString::Printf(TEXT("room %d->%d gap/overlap: %d != %d"),
					i, i + 1, Room.Origin.X + Chunk.Width, Next.Origin.X);
				return false;
			}

			// 门对齐：高度必须完全一致
			const int32 PrevDoorZ = Room.Origin.Y + RightDoor.Y;
			const int32 NextDoorZ = Next.Origin.Y + LeftDoor.Y;
			if (PrevDoorZ != NextDoorZ)
			{
				OutError = FString::Printf(TEXT("room %d->%d door Z mismatch: %d != %d"),
					i, i + 1, PrevDoorZ, NextDoorZ);
				return false;
			}
			if (RightDoor.Height != LeftDoor.Height)
			{
				OutError = FString::Printf(TEXT("room %d->%d door height mismatch: %d != %d"),
					i, i + 1, RightDoor.Height, LeftDoor.Height);
				return false;
			}
		}

		// 出生点必须站在空地里，且头顶也是空的
		const FRVRoomPlacement& First = Layout.Rooms[0];
		const FRVRoomChunk& FirstChunk = Library[First.ChunkIndex];
		const int32 LocalX = FMath::FloorToInt(Layout.PlayerStart.X / RV_CELL_SIZE) - First.Origin.X;
		const int32 FeetZ = FMath::FloorToInt((Layout.PlayerStart.Z - 100.0f) / RV_CELL_SIZE);
		const int32 LocalY = FeetZ - First.Origin.Y;

		if (LocalX < 0 || LocalX >= FirstChunk.Width || LocalY < 0 || LocalY >= FirstChunk.Height)
		{
			OutError = FString::Printf(TEXT("player start outside first room (cell %d,%d)"), LocalX, LocalY);
			return false;
		}
		if (FirstChunk.IsSolid(LocalX, LocalY) || FirstChunk.IsSolid(LocalX, LocalY + 1))
		{
			OutError = FString::Printf(TEXT("player start inside solid cell (%d,%d)"), LocalX, LocalY);
			return false;
		}

		return true;
	}
}
