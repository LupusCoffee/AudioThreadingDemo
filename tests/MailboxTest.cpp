//Stress test for the mailbox: two threads hammer it with millions of numbered items,
//and the receiver checks that every single one arrives, once, in order.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>
#include <vector>
#include "Mailbox.h"


static const uint64_t ItemCount = 20'000'000;


//Tests
static bool TestOneByOne()
{
	//tiny mailbox on purpose, so it is constantly full or empty (the hardest case)
	Mailbox<uint64_t> TestMailbox(64);
	std::atomic<bool> bInOrder{true};

	std::thread Receiver([&]
	{
		uint64_t Expected = 0;
		uint64_t Item = 0;

		while (Expected < ItemCount)
		{
			if (!TestMailbox.Pop(Item))
			{
				std::this_thread::yield();
				continue;
			}

			if (Item != Expected)
			{
				bInOrder = false;
				return;
			}

			Expected++;
		}
	});

	uint64_t Next = 0;
	while (Next < ItemCount && bInOrder)
	{
		if (TestMailbox.Push(Next)) Next++;
		else std::this_thread::yield();
	}

	Receiver.join();
	return bInOrder;
}

static bool TestInPieces()
{
	//many items at a time, in pieces of changing size
	Mailbox<uint64_t> TestMailbox(1024);
	std::atomic<bool> bInOrder{true};

	std::thread Receiver([&]
	{
		std::vector<uint64_t> Piece(300);
		uint64_t Expected = 0;
		size_t Size = 1;

		while (Expected < ItemCount)
		{
			size_t Received = TestMailbox.PopMany(Piece.data(), Size);

			for (size_t i = 0; i < Received; i++)
			{
				if (Piece[i] != Expected)
				{
					bInOrder = false;
					return;
				}

				Expected++;
			}

			if (Received == 0) std::this_thread::yield();

			Size = Size % 300 + 1;
		}
	});

	std::vector<uint64_t> Piece(257);
	uint64_t Next = 0;
	size_t Size = 1;

	while (Next < ItemCount && bInOrder)
	{
		size_t Count = Size;
		if (Count > ItemCount - Next) Count = (size_t)(ItemCount - Next);

		for (size_t i = 0; i < Count; i++)
			Piece[i] = Next + i;

		size_t Sent = TestMailbox.PushMany(Piece.data(), Count);
		Next += Sent;

		if (Sent == 0) std::this_thread::yield();

		Size = Size % 257 + 1;
	}

	Receiver.join();
	return bInOrder;
}


//Running
static bool Run(const char* Name, bool (*Test)())
{
	auto StartTime = std::chrono::steady_clock::now();
	bool bPassed = Test();
	double Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - StartTime).count();

	printf("%-12s %s  (%llu items in %.2f seconds)\n", Name, bPassed ? "PASSED" : "FAILED", (unsigned long long)ItemCount, Seconds);

	return bPassed;
}

int main()
{
	bool bPassed = true;
	bPassed &= Run("one by one", TestOneByOne);
	bPassed &= Run("in pieces", TestInPieces);

	printf(bPassed ? "All mailbox tests passed.\n" : "A MAILBOX TEST FAILED.\n");

	return bPassed ? 0 : 1;
}
