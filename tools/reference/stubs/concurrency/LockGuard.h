// Reference harness stub (SimpleGo, AGPL-3.0): single-threaded harness, locks do nothing.
#pragma once
namespace concurrency
{
class Lock
{
  public:
    void lock() {}
    void unlock() {}
};
class LockGuard
{
  public:
    explicit LockGuard(Lock *) {}
};
} // namespace concurrency
