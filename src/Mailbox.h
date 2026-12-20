#pragma once


//Includes
#include <atomic>
#include <cstddef>
#include <memory>
#include <type_traits>


#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)	//padding from alignas --> intended
#endif


//Lock-free ring buffer for exactly TWO threads.
//One thread only pushes (producer), one other thread only pops (consumer).
//They never touch the same slot, so no locks and no waiting --> safe for the audio thread.
template <typename T>
class Mailbox
{
	static_assert(std::is_trivially_copyable<T>::value, "Mailbox items must be trivially copyable");

public:
	explicit Mailbox(size_t MinCapacity)
	{
		//power of two, so wrapping around is just a bit mask
		Capacity = 1;
		while (Capacity < MinCapacity) Capacity <<= 1;

		Mask = Capacity - 1;
		Slots = std::make_unique<T[]>(Capacity);
	}

	Mailbox(const Mailbox&) = delete;
	Mailbox& operator=(const Mailbox&) = delete;


	//Producer Thread Only
	bool Push(const T& Item)
	{
		size_t Write = WritePos.load(std::memory_order_relaxed);
		size_t Read = ReadPos.load(std::memory_order_acquire);
		if (Write - Read == Capacity) return false;	//full

		Slots[Write & Mask] = Item;

		//storing the new position is what hands the slot over to the consumer
		WritePos.store(Write + 1, std::memory_order_release);
		return true;
	}

	size_t PushMany(const T* Items, size_t Count)
	{
		size_t Write = WritePos.load(std::memory_order_relaxed);
		size_t Read = ReadPos.load(std::memory_order_acquire);

		size_t FreeSlots = Capacity - (Write - Read);
		if (Count > FreeSlots) Count = FreeSlots;

		for (size_t i = 0; i < Count; i++)
			Slots[(Write + i) & Mask] = Items[i];

		WritePos.store(Write + Count, std::memory_order_release);
		return Count;
	}


	//Consumer Thread Only
	bool Pop(T& OutItem)
	{
		size_t Read = ReadPos.load(std::memory_order_relaxed);
		size_t Write = WritePos.load(std::memory_order_acquire);
		if (Read == Write) return false;	//empty

		OutItem = Slots[Read & Mask];

		//...and this hands the slot back to the producer
		ReadPos.store(Read + 1, std::memory_order_release);
		return true;
	}

	size_t PopMany(T* OutItems, size_t Count)
	{
		size_t Read = ReadPos.load(std::memory_order_relaxed);
		size_t Write = WritePos.load(std::memory_order_acquire);

		size_t Waiting = Write - Read;
		if (Count > Waiting) Count = Waiting;

		for (size_t i = 0; i < Count; i++)
			OutItems[i] = Slots[(Read + i) & Mask];

		ReadPos.store(Read + Count, std::memory_order_release);
		return Count;
	}


	//Any Thread
	//can already be outdated when it returns --> only for display / "is there room" checks
	size_t GetSizeApprox() const
	{
		size_t Read = ReadPos.load(std::memory_order_acquire);
		size_t Write = WritePos.load(std::memory_order_acquire);
		return Write - Read;
	}

	size_t GetCapacity() const { return Capacity; }


private:
	std::unique_ptr<T[]> Slots;
	size_t Capacity = 0;
	size_t Mask = 0;

	//own cache line each, otherwise the two threads slow each other down (false sharing)
	alignas(64) std::atomic<size_t> WritePos{0};
	alignas(64) std::atomic<size_t> ReadPos{0};
};


#ifdef _MSC_VER
#pragma warning(pop)
#endif
