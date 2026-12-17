#pragma once

#include "sscanf.h"
#include "core/q_platform.h"

#include <cassert>
#include <iostream>
#include <span>
#include <string>

namespace Q
{
	enum class Ordering : int
	{
		LT = -1,
		EQ = 0,
		GT = 1
	};
	Ordering stricmp( const std::span< const char >& lhs, const std::span< const char >& rhs ) NOEXCEPT;
	/// Case-insensitive less comparator for char spans; e.g. for case insensitive std::map
	struct CStringViewILess
	{
		bool operator()( const std::span< const char >& lhs, const std::span< const char >& rhs ) const NOEXCEPT
		{
			return stricmp( lhs, rhs ) == Ordering::LT;
		}
	};

	std::span< const char > substr( const std::span< const char >& lhs, const std::string::size_type pos = 0, const std::string::size_type count = std::string::npos );

	int svtoi( const std::span< const char >& view );
	float svtof( const std::span< const char >& view );
}

// operator<< overloads
namespace std
{
	inline std::ostream& operator<<( std::ostream& stream, Q::Ordering ordering )
	{
		switch( ordering )
		{
		case Q::Ordering::EQ:
			return stream << "EQ";
		case Q::Ordering::LT:
			return stream << "LT";
		case Q::Ordering::GT:
			return stream << "GT";
		default:
			assert( false );
			return stream;
		}
	}
}
