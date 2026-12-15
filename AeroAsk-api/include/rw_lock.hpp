
#pragma once
// rw_lock.hpp -- a read/write lock where a WAITING WRITER goes first.
//
// Why not std::shared_mutex? On many systems it favours readers: while searches keep arriving, a thread that wants
// to add a document may wait for a very long time ("writer starvation"). Here, as soon as a writer is waiting,
// new readers wait behind it, so adding a document always completes quickly.
//
// Rules of use: many readers (searches) may hold the lock together; a writer (adding a document) holds it alone.
// A thread must NOT take the shared lock again while it already holds it (that could deadlock behind a writer).
 
#include <condition_variable>
#include <mutex>
 
namespace aero {
 
class WriterPriorityLock {
public:
    void lock_shared() {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [&] { return !writing_ && waiting_writers_ == 0; });
        ++readers_;
    }
    void unlock_shared() {
        std::unique_lock<std::mutex> lk(m_);
        if (--readers_ == 0) cv_.notify_all();
    }
     void lock() {
        std::unique_lock<std::mutex> lk(m_);
        ++waiting_writers_;
        cv_.wait(lk, [&] { return !writing_ && readers_ == 0; });
        --waiting_writers_;
        writing_ = true;
    }
    void unlock() {
        { std::lock_guard<std::mutex> lk(m_); writing_ = false; }
        cv_.notify_all();
    }

private:
    std::mutex m_;
    std::condition_variable cv_;
    int readers_ = 0;
    int waiting_writers_ = 0;
    bool writing_ = false;
};

} // namespace aero
