#ifndef TEXASSOLVER_ACTIVITYGUARD_H
#define TEXASSOLVER_ACTIVITYGUARD_H

// RAII guard for long-running work (building trees, solving, saving).
// On macOS it holds an NSProcessInfo activity, which disables App Nap and
// prevents idle system sleep until the guard is destroyed; `pmset -g assertions`
// lists it with the given reason. It is a no-op on other platforms.
class ActivityGuard {
public:
    explicit ActivityGuard(const char *reason);
    ~ActivityGuard();
    ActivityGuard(const ActivityGuard &) = delete;
    ActivityGuard &operator=(const ActivityGuard &) = delete;

#if defined(__APPLE__)
private:
    const void *activity = nullptr;
#endif
};

#if !defined(__APPLE__)
inline ActivityGuard::ActivityGuard(const char *) {}
inline ActivityGuard::~ActivityGuard() {}
#endif

#endif // TEXASSOLVER_ACTIVITYGUARD_H
