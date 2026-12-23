#include "pch.h"
#include <climits>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <new>
#include <utility>
#include <string>
#include <iostream>

#define ARRAY_TEST

template <typename T>
class Array final {
    static_assert(alignof(T) <= alignof(std::max_align_t),
        "malloc does not guarantee extended alignment");

public:
    Array() : Array(kDefaultCapacity) {}

    explicit Array(int capacity) : capacity_(capacity) {
        if (capacity == 0) return;
        constexpr auto kMaxCount = std::numeric_limits<std::size_t>::max() / sizeof(T);
        if (capacity < 0 || static_cast<std::size_t>(capacity) > kMaxCount) {
            throw std::bad_alloc();
        }

        data_ = static_cast<T*>(std::malloc(sizeof(T) * capacity));
        if (data_ == nullptr) throw std::bad_alloc();
    }

    Array(const Array& other) : Array(other.capacity_) {
        for (int i = 0; i < other.size_; ++i) {
            ::new (data_ + i) T(other.data_[i]);
            ++size_;
        }
    }

    Array(Array&& other) noexcept { Swap(other); }
    Array& operator=(Array other) {
        Swap(other);
        return *this;  
    }

    ~Array() {
        DestroyRange(0, size_);
        std::free(data_);
    }

    int size() const { return size_; }

    
    T& operator[](int index) { return data_[index]; }
    const T& operator[](int index) const { return data_[index]; }

    int insert(const T& value) { return insert(size_, value); }


    int insert(int index, const T& value) {
        if (index == size_ && size_ < capacity_) {
            ::new (data_ + size_) T(value);
            ++size_;
            return index;
        }

        T saved(value);
        if (size_ == capacity_) Grow();

        int hole = size_;
        try {
            while (hole > index) {
                Relocate(hole - 1, hole);
                --hole;
            }
            ::new (data_ + index) T(std::move_if_noexcept(saved));
        }
        catch (...) {
            DestroyRange(hole + 1, size_ + 1);
            size_ = hole;
            throw;
        }
        ++size_;
        return index;
    }


    void remove(int index) {
        data_[index].~T();
        int hole = index;
        try {
            while (hole + 1 < size_) {
                Relocate(hole + 1, hole);
                ++hole;
            }
        }
        catch (...) {
            DestroyRange(hole + 1, size_);
            size_ = hole;
            throw;
        }
        --size_;
    }

    class ConstIterator {
    public:
        ConstIterator(const Array& array, int index, int step)
            : array_(array), index_(index), step_(step) {
        }

        const T& get() const { return array_[index_]; }
        void next() { index_ += step_; }
        bool hasNext() const { return index_ >= 0 && index_ < array_.size(); }

    protected:
        const Array& array_;
        int index_;
        int step_;
    };

    class Iterator : public ConstIterator {
    public:
        Iterator(Array& array, int index, int step)
            : ConstIterator(array, index, step), writable_(array) {
        }

        void set(const T& value) { writable_[this->index_] = value; }

    private:
        Array& writable_;
    };

    Iterator iterator() { return Iterator(*this, 0, 1); }
    ConstIterator iterator() const { return ConstIterator(*this, 0, 1); }

    Iterator reverseIterator() { return Iterator(*this, size_ - 1, -1); }
    ConstIterator reverseIterator() const {
        return ConstIterator(*this, size_ - 1, -1);
    }

private:
    static constexpr int kDefaultCapacity = 8;
    T* data_ = nullptr;
    int size_ = 0;
    int capacity_ = 0;

    void Swap(Array& other) noexcept {
        std::swap(data_, other.data_);
        std::swap(size_, other.size_);
        std::swap(capacity_, other.capacity_);
    }

    void DestroyRange(int first, int last) {
        for (int i = first; i < last; ++i) data_[i].~T();
    }


    void Relocate(int from, int to) {
        ::new (data_ + to) T(std::move_if_noexcept(data_[from]));
        data_[from].~T();
    }

    void Grow() {
        if (capacity_ > INT_MAX / 2) throw std::bad_alloc();
        Array larger(capacity_ == 0 ? 1 : capacity_ * 2);
        for (int i = 0; i < size_; ++i) {
            ::new (larger.data_ + i) T(std::move_if_noexcept(data_[i]));
            ++larger.size_;
        }
        Swap(larger);
    }
};

#ifdef ARRAY_TEST

namespace {

    TEST(ArrayTest, EmptyAndZeroCapacity) {
        Array<int> a(0);
        EXPECT_EQ(a.size(), 0);
        EXPECT_FALSE(a.iterator().hasNext());
        EXPECT_FALSE(a.reverseIterator().hasNext());
        EXPECT_EQ(a.insert(42), 0);
        EXPECT_EQ(a.insert(17), 1);
        ASSERT_EQ(a.size(), 2);
        EXPECT_EQ(a[0], 42);
        EXPECT_EQ(a[1], 17);
    }

    TEST(ArrayTest, InsertAtBeginningMiddleAndEnd) {
        Array<int> a;
        EXPECT_EQ(a.insert(2), 0);
        EXPECT_EQ(a.insert(0, 1), 0);
        EXPECT_EQ(a.insert(a.size(), 4), 2);
        EXPECT_EQ(a.insert(2, 3), 2);
        ASSERT_EQ(a.size(), 4);
        for (int i = 0; i < a.size(); ++i) EXPECT_EQ(a[i], i + 1);
    }

    TEST(ArrayTest, RemoveAtBeginningMiddleAndEndKeepsBuffer) {
        Array<int> a(5);
        for (int i = 1; i <= 5; ++i) a.insert(i);
        int* buffer = &a[0];
        a.remove(0);             // 2, 3, 4, 5
        a.remove(1);             // 2, 4, 5
        a.remove(a.size() - 1);  // 2, 4
        ASSERT_EQ(a.size(), 2);
        EXPECT_EQ(a[0], 2);
        EXPECT_EQ(a[1], 4);
        a.insert(6);
        a.insert(7);
        a.insert(8);
        EXPECT_EQ(&a[0], buffer);
    }

    //Тест со строками
    TEST(ArrayTest, StringsSurviveRepeatedGrowth) {
        Array<std::string> a(1);
        const std::string first(100, 'a');
        const std::string second(200, 'b');
        a.insert(first);
        a.insert(second);  
        ASSERT_EQ(a.size(), 2);
        EXPECT_EQ(a[0], first);
        EXPECT_EQ(a[1], second);
        a.insert("third");
        ASSERT_EQ(a.size(), 3);
        EXPECT_EQ(a[0], first);
        EXPECT_EQ(a[1], second);
        EXPECT_EQ(a[2], "third");
    }

    TEST(ArrayTest, InsertOwnElementWithAndWithoutGrowth) {
        for (int capacity : {3, 6}) {
            Array<std::string> a(capacity);
            a.insert("one");
            a.insert("two");
            a.insert("three");
            a.insert(0, a[2]);
            ASSERT_EQ(a.size(), 4);
            EXPECT_EQ(a[0], "three");
            EXPECT_EQ(a[1], "one");
            EXPECT_EQ(a[2], "two");
            EXPECT_EQ(a[3], "three");
            a.insert(a[1]);
            EXPECT_EQ(a[4], "one");
        }
    }

    TEST(ArrayTest, CopyAndAssignmentAreIndependent) {
        Array<std::string> a;
        a.insert("original");
        Array<std::string> copy(a);
        Array<std::string> assigned;
        assigned.insert("old");
        assigned = a;
        a[0] = "changed";
        EXPECT_EQ(copy[0], "original");
        EXPECT_EQ(assigned[0], "original");
        copy[0] = "copy";
        EXPECT_EQ(assigned[0], "original");
        a = a;
        EXPECT_EQ(a[0], "changed");
    }

    TEST(ArrayTest, MoveTransfersBufferAndSourceIsReusable) {
        Array<std::string> a;
        a.insert("text");
        auto* address = &a[0];
        Array<std::string> b(std::move(a));
        EXPECT_EQ(a.size(), 0);
        EXPECT_EQ(&b[0], address);
        Array<std::string> c;
        c.insert("old");
        c = std::move(b);
        EXPECT_EQ(b.size(), 0);
        EXPECT_EQ(&c[0], address);
        EXPECT_EQ(c[0], "text");
        a.insert("again");
        EXPECT_EQ(a[0], "again");
    }

    TEST(ArrayTest, SingleElementAndRemovalToEmpty) {
        Array<int> a;
        a.insert(7);
        auto it = a.reverseIterator();
        ASSERT_TRUE(it.hasNext());
        EXPECT_EQ(it.get(), 7);
        it.next();
        EXPECT_FALSE(it.hasNext());
        a.remove(0);
        EXPECT_EQ(a.size(), 0);
        EXPECT_FALSE(a.iterator().hasNext());
        EXPECT_FALSE(a.reverseIterator().hasNext());
    }

    TEST(ArrayTest, MutableIteratorsVisitBothEnds) {
        Array<int> a;
        for (int i = 1; i <= 10; ++i) a.insert(i);
        int count = 0;
        for (auto it = a.iterator(); it.hasNext(); it.next()) {
            EXPECT_EQ(it.get(), count + 1);
            it.set(it.get() * 2);
            ++count;
        }
        EXPECT_EQ(count, 10);
        for (auto it = a.reverseIterator(); it.hasNext(); it.next()) {
            EXPECT_EQ(it.get(), count * 2);
            it.set(it.get() + 1);
            --count;
        }
        EXPECT_EQ(count, 0);
        EXPECT_EQ(a[0], 3);
        EXPECT_EQ(a[9], 21);
    }

    TEST(ArrayTest, ConstIteratorsVisitBothEnds) {
        Array<int> a;
        for (int i = 1; i <= 5; ++i) a.insert(i);
        const Array<int>& view = a;
        int count = 0;
        for (auto it = view.iterator(); it.hasNext(); it.next()) {
            EXPECT_EQ(it.get(), view[count]);
            ++count;
        }
        EXPECT_EQ(count, 5);
        for (auto it = view.reverseIterator(); it.hasNext(); it.next()) {
            --count;
            EXPECT_EQ(it.get(), view[count]);
        }
        EXPECT_EQ(count, 0);
    }

    struct Item {
        static inline int alive = 0;
        static inline int moves = 0;
        int value;

        explicit Item(int n) : value(n) { ++alive; }
        Item(const Item& other) : value(other.value) { ++alive; }
        Item(Item&& other) noexcept : value(other.value) {
            ++alive;
            ++moves;
        }
        Item& operator=(const Item&) = delete;
        Item& operator=(Item&&) = delete;
        ~Item() { --alive; }
    };

    TEST(ArrayTest, GrowthAndShiftsUseConstructors) {
        Item::moves = 0;
        {
            Array<Item> a(1);
            EXPECT_EQ(Item::alive, 0);
            a.insert(Item(1));
            a.insert(Item(3));
            EXPECT_GE(Item::moves, 2);
            a.insert(1, Item(2));
            EXPECT_EQ(Item::alive, 3);
            EXPECT_EQ(a[1].value, 2);
            a.remove(0);
            EXPECT_EQ(Item::alive, 2);
            EXPECT_EQ(a[0].value, 2);
            EXPECT_EQ(a[1].value, 3);
        }
        EXPECT_EQ(Item::alive, 0);
    }

    struct CopyOnly {
        explicit CopyOnly(int n) : value(n) {}
        CopyOnly(const CopyOnly&) = default;
        CopyOnly(CopyOnly&&) = delete;
        CopyOnly& operator=(const CopyOnly&) = delete;
        int value;
    };

    TEST(ArrayTest, CopyWhenMoveIsUnavailable) {
        Array<CopyOnly> a(1);
        a.insert(CopyOnly(2));
        a.insert(0, CopyOnly(1));
        EXPECT_EQ(a[0].value, 1);
        a.remove(0);
        EXPECT_EQ(a[0].value, 2);
    }

}  // namespace

#else

int main() {
    Array<int> a;
    for (int i = 1; i <= 10; ++i) a.insert(i);
    for (int i = 0; i < a.size(); ++i) a[i] *= 2;

    for (auto it = a.iterator(); it.hasNext(); it.next()) {
        std::cout << it.get() << ' ';
    }
    std::cout << '\n';
    for (auto it = a.reverseIterator(); it.hasNext(); it.next()) {
        std::cout << it.get() << ' ';
    }
    std::cout << '\n';
}

#endif
