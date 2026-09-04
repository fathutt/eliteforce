//
// Calls specified callbacks on scope enter (optional) and exit.
//


#ifndef DF3_SCOPE_GUARD_INCLUDED
#define DF3_SCOPE_GUARD_INCLUDED


#include <functional>
#include <utility>


namespace df3
{


class ScopeGuard
{
public:
	using Callback = std::function<void()>;


	ScopeGuard(
		Callback leave_callback) :
			leave_callback_(leave_callback)
	{
	}

	ScopeGuard(
		Callback enter_callback,
		Callback leave_callback) :
		ScopeGuard(leave_callback)
	{
		enter_callback();
	}

	ScopeGuard(
		const ScopeGuard& that) = delete;

	ScopeGuard& operator=(
		const ScopeGuard& that) = delete;

	~ScopeGuard()
	{
		leave_callback_();
	}


private:
	Callback leave_callback_;
}; // ScopeGuard


} // df3


#endif // DF3_SCOPE_GUARD_INCLUDED
