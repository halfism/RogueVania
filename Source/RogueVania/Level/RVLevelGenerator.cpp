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
	// 支线也要进指纹：否则"同种子同布局"会在支线被换掉时误判通过。
	for (const FRVRoomPlacement& Branch : Branches)
	{
		Mix(static_cast<uint32>(Branch.ChunkIndex + 5000));
		Mix(static_cast<uint32>(Branch.Origin.X + 100000));
		Mix(static_cast<uint32>(Branch.Origin.Y + 100000));
	}
	return Hash;
}

namespace
{
	/** 一个可站立点：脚底高度 = (Y+1) * CELL。 */
	struct FStandPoint
	{
		int32 X = 0;
		int32 Y = 0;
	};

	/** 这一格能不能站人：本身是实心/薄板，且头顶两格没有实心。 */
	bool IsStandable(const FRVRoomChunk& Chunk, int32 X, int32 Y)
	{
		const uint8 Cell = Chunk.CellAt(X, Y);
		if (Cell == static_cast<uint8>(ERVCell::Empty))
		{
			return false;
		}
		// 薄板是单向的：头顶有薄板不算堵（站着能穿过去跳），只有实心才挡。
		// 注意**超出房间顶部不算实心** —— 洞口那一级台阶正上方就是壁龛，
		// 按 CellAt 的"越界当墙"去判会把最高一级台阶误判成站不了。
		for (int32 k = 1; k <= 2; ++k)
		{
			const int32 AboveY = Y + k;
			if (AboveY < Chunk.Height && Chunk.IsSolid(X, AboveY))
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * 竖井可攀性检查（M6）。
	 *
	 * 判据不是"看着能爬"，而是**真的按跳跃参数算一遍**：把房间里所有可站立点建成图，
	 * 边 = 一跳能到（上升 ≤1 格、横向 ≤4 格）或直接掉下去，然后从最底层 BFS，
	 * 看能不能走到"洞口正下方那一级"。站立点脚底离壁龛地板（= Height*CELL）超过跳高就算不可攀。
	 *
	 * 这条断言是整批里最值的一条：房间块是手写 ASCII，改错一个 '-' 就会变成"看得见上不去"，
	 * 而那种错只有真人爬一次才发现。
	 */
	bool CheckShaftClimb(const FRVRoomChunk& Chunk, const FRVShaft& Shaft, FString& OutError)
	{
		constexpr float JumpHeight = 172.8f;   // M1 实测单跳高度，留 0 余量
		const int32 MaxRise = 1;               // 一格 = 100uu < 172.8
		const int32 MaxGap = 4;                // 一跳能横移的格数（滞空 0.68s × 750uu/s ÷ 100）

		TArray<FStandPoint> Points;
		for (int32 Y = 0; Y < Chunk.Height; ++Y)
		{
			for (int32 X = 0; X < Chunk.Width; ++X)
			{
				if (IsStandable(Chunk, X, Y))
				{
					FStandPoint P;
					P.X = X;
					P.Y = Y;
					Points.Add(P);
				}
			}
		}
		if (Points.Num() == 0)
		{
			OutError = TEXT("no standable cell");
			return false;
		}

		// 起点：最底下那一层里最靠左的一个（左门进来的落点）。
		int32 StartIdx = 0;
		for (int32 i = 1; i < Points.Num(); ++i)
		{
			if (Points[i].Y < Points[StartIdx].Y
				|| (Points[i].Y == Points[StartIdx].Y && Points[i].X < Points[StartIdx].X))
			{
				StartIdx = i;
			}
		}

		TArray<bool> Seen;
		Seen.SetNumZeroed(Points.Num());
		TArray<int32> Queue;
		Queue.Add(StartIdx);
		Seen[StartIdx] = true;

		int32 BestTopY = Points[StartIdx].Y;
		bool bReachedShaft = false;

		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FStandPoint From = Points[Queue[Head]];
			if (From.X >= Shaft.X && From.X < Shaft.X + Shaft.Width)
			{
				bReachedShaft = true;
				BestTopY = FMath::Max(BestTopY, From.Y);
			}

			for (int32 i = 0; i < Points.Num(); ++i)
			{
				if (Seen[i])
				{
					continue;
				}
				const FStandPoint To = Points[i];
				const int32 Dx = FMath::Abs(To.X - From.X);
				const int32 Dy = To.Y - From.Y;
				if (Dx > MaxGap)
				{
					continue;
				}
				const bool bJump = (Dy >= 0 && Dy <= MaxRise);
				const bool bFall = (Dy < 0);
				if (!bJump && !bFall)
				{
					continue;
				}
				// 水平直线中间被实心挡住就过不去（薄板不挡）
				bool bBlocked = false;
				const int32 Step = (To.X >= From.X) ? 1 : -1;
				for (int32 X = From.X + Step; X != To.X; X += Step)
				{
					if (Chunk.IsSolid(X, FMath::Max(From.Y, To.Y)))
					{
						bBlocked = true;
						break;
					}
				}
				if (bBlocked)
				{
					continue;
				}
				Seen[i] = true;
				Queue.Add(i);
			}
		}

		if (!bReachedShaft)
		{
			OutError = FString::Printf(TEXT("%s: shaft x=%d unreachable on foot"), *Chunk.Id.ToString(), Shaft.X);
			return false;
		}

		// 壁龛地板 = 天花板那一行的顶面 = Height * CELL
		const float ShelfZ = Chunk.Height * RV_CELL_SIZE;
		const float BestFootZ = (BestTopY + 1) * RV_CELL_SIZE;
		if (ShelfZ - BestFootZ > JumpHeight + 1.0f)
		{
			OutError = FString::Printf(TEXT("%s: vault shelf %.0fuu above best footing %.0fuu (> jump %.0f)"),
				*Chunk.Id.ToString(), ShelfZ, BestFootZ, JumpHeight);
			return false;
		}
		return true;
	}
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
		TArray<int32> Forks;
		RVRoomLibrary::CollectByTag(TEXT("start"), Starts);
		RVRoomLibrary::CollectByTag(TEXT("straight"), Straights);
		RVRoomLibrary::CollectByTag(TEXT("end"), Ends);
		RVRoomLibrary::CollectByTag(TEXT("fork"), Forks);

		if (Starts.Num() == 0 || Straights.Num() == 0 || Ends.Num() == 0)
		{
			UE_LOG(LogRV, Error, TEXT("[RV] room library missing start/straight/end tag"));
			return Layout;
		}

		FRandomStream Rng(Seed);

		// 支线挂点必须**每局都有**：抽签抽不到 fork 的话"一局里至少一条支线"就不成立，
		// 而支线是本批的交付物，不能靠概率。所以在中间房里钉一个位置强制用 fork。
		const int32 ForkSlot = (Forks.Num() > 0 && RoomCount >= 4)
			? Rng.RandRange(1, RoomCount - 2)
			: INDEX_NONE;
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
			else if (i == ForkSlot)
			{
				ChunkIndex = Forks[Rng.RandRange(0, Forks.Num() - 1)];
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

		// ---- 支线：给带天花板洞的主房挂一间壁龛（M6）----
		// 壁龛**直接叠在主房头顶**，不额外插走廊房间：它的入口本来就是主房天花板上那个洞。
		// 这样主链的房间顺序、门对齐、刷怪范围一个都不用动 —— 支线对主链是"透明的"。
		TArray<int32> VaultTreasure;
		TArray<int32> VaultShop;
		RVRoomLibrary::CollectByTag(TEXT("vault_treasure"), VaultTreasure);
		RVRoomLibrary::CollectByTag(TEXT("vault_shop"), VaultShop);

		if (VaultTreasure.Num() > 0 && VaultShop.Num() > 0)
		{
			for (int32 i = 0; i < Layout.Rooms.Num() && Layout.Branches.Num() == 0; ++i)
			{
				const FRVRoomPlacement& Room = Layout.Rooms[i];
				const FRVRoomChunk& Host = Library[Room.ChunkIndex];
				if (Host.Shafts.Num() == 0)
				{
					continue;
				}

				const FRVShaft& Shaft = Host.Shafts[0];
				const bool bShop = (Rng.RandRange(0, 1) == 1);
				const TArray<int32>& Pool = bShop ? VaultShop : VaultTreasure;
				const int32 VaultIndex = Pool[Rng.RandRange(0, Pool.Num() - 1)];
				const FRVRoomChunk& Vault = Library[VaultIndex];

				// 壁龛最后一行（薄板地板）正好压在宿主的天花板那一行上：
				// 薄板只有 20uu 厚，会埋进天花板顶部 —— 除了洞口那几格，其余全在岩石里，
				// 玩家只在洞里看得见它，正好当"落脚面"。
				FRVRoomPlacement Branch;
				Branch.ChunkIndex = VaultIndex;
				Branch.Origin.Y = Room.Origin.Y + Host.Height - 1;
				// X：让壁龛内腔（x=1..Width-2）盖住整个洞口
				Branch.Origin.X = Room.Origin.X + Shaft.X
					- FMath::Max(1, (Vault.Width - Shaft.Width) / 2);

				FRVBranchLink Link;
				Link.HostRoom = i;
				Link.BranchIndex = Layout.Branches.Num();
				Layout.Branches.Add(Branch);
				Layout.BranchLinks.Add(Link);
			}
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

		// 支线也算进包围盒：视差背景、相机边界都吃这个数。
		for (const FRVRoomPlacement& Branch : Layout.Branches)
		{
			const FRVRoomChunk& Chunk = Library[Branch.ChunkIndex];
			Layout.Min.X = FMath::Min(Layout.Min.X, Branch.Origin.X);
			Layout.Max.X = FMath::Max(Layout.Max.X, Branch.Origin.X + Chunk.Width);
			Layout.Max.Y = FMath::Max(Layout.Max.Y, Branch.Origin.Y + Chunk.Height);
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

		// ---- 支线 ----
		for (const FRVBranchLink& Link : Layout.BranchLinks)
		{
			if (!Layout.Rooms.IsValidIndex(Link.HostRoom) || !Layout.Branches.IsValidIndex(Link.BranchIndex))
			{
				OutError = TEXT("branch link out of range");
				return false;
			}

			const FRVRoomPlacement& HostRoom = Layout.Rooms[Link.HostRoom];
			const FRVRoomChunk& Host = Library[HostRoom.ChunkIndex];
			const FRVRoomPlacement& Branch = Layout.Branches[Link.BranchIndex];
			const FRVRoomChunk& Vault = Library[Branch.ChunkIndex];

			if (Host.Shafts.Num() == 0)
			{
				OutError = FString::Printf(TEXT("branch host %d has no ceiling shaft"), Link.HostRoom);
				return false;
			}

			// 壁龛必须紧贴宿主天花板那一行（叠上一层）
			const int32 ExpectedY = HostRoom.Origin.Y + Host.Height - 1;
			if (Branch.Origin.Y != ExpectedY)
			{
				OutError = FString::Printf(TEXT("branch y=%d, expected %d"), Branch.Origin.Y, ExpectedY);
				return false;
			}

			// 洞口正下方必须有落脚面：壁龛最后一行（Y=0）在洞的每一格都应该是薄板
			const FRVShaft& Shaft = Host.Shafts[0];
			for (int32 k = 0; k < Shaft.Width; ++k)
			{
				const int32 VaultX = HostRoom.Origin.X + Shaft.X + k - Branch.Origin.X;
				if (VaultX < 0 || VaultX >= Vault.Width)
				{
					OutError = FString::Printf(TEXT("branch does not cover shaft cell %d"), Shaft.X + k);
					return false;
				}
				if (Vault.CellAt(VaultX, 0) != static_cast<uint8>(ERVCell::Platform))
				{
					OutError = FString::Printf(TEXT("branch floor not a platform over shaft cell %d"), Shaft.X + k);
					return false;
				}
			}

			// 只许和宿主重叠一行（薄板埋进天花板那一行），再多吃到别的房间就是布局撞车
			for (int32 i = 0; i < Layout.Rooms.Num(); ++i)
			{
				const FRVRoomPlacement& Other = Layout.Rooms[i];
				const FRVRoomChunk& OtherChunk = Library[Other.ChunkIndex];
				const int32 OverlapX = FMath::Min(Branch.Origin.X + Vault.Width, Other.Origin.X + OtherChunk.Width)
					- FMath::Max(Branch.Origin.X, Other.Origin.X);
				const int32 OverlapY = FMath::Min(Branch.Origin.Y + Vault.Height, Other.Origin.Y + OtherChunk.Height)
					- FMath::Max(Branch.Origin.Y, Other.Origin.Y);
				if (OverlapX > 0 && OverlapY > 1)
				{
					OutError = FString::Printf(TEXT("branch overlaps room %d by %d rows"), i, OverlapY);
					return false;
				}
			}

			// 手写 ASCII 最容易犯的错：梯子缺一级、洞口底下站不住。这里按跳跃参数真跑一遍。
			FString ClimbError;
			if (!CheckShaftClimb(Host, Shaft, ClimbError))
			{
				OutError = ClimbError;
				return false;
			}
		}

		return true;
	}
}
