#include "string.h"
#include "sscanf.h"

#include <cctype>
#include <algorithm>
#include <stdexcept>

namespace Q
{
	Ordering stricmp( const std::span< const char >& lhs, const std::span< const char >& rhs ) NOEXCEPT
	{
		auto lIt = lhs.begin();
		auto rIt = rhs.begin();
		auto lEnd = lhs.end();
		auto rEnd = rhs.end();
		while( lIt != lEnd )
		{
			if( rIt == rEnd )
			{
				// rhs is prefix of lhs
				return Ordering::GT;
			}
			const int lc = std::tolower( static_cast< unsigned char >( *lIt ) );
			const int rc = std::tolower( static_cast< unsigned char >( *rIt ) );
			if( lc < rc )
			{
				return Ordering::LT;
			}
			if( lc > rc )
			{
				return Ordering::GT;
			}
			++lIt;
			++rIt;
		}
		if( rIt == rEnd )
		{
			// lhs == rhs
			return Ordering::EQ;
		}
		// lhs is a prefix of rhs
		return Ordering::LT;
	}

	std::span< const char > substr( const std::span< const char >& lhs, const std::string::size_type pos, const std::string::size_type count )
	{
		if( pos > lhs.size() )
		{
			throw std::out_of_range( "Q::substr called with out-of-bounds pos parameter!" );
		}
		const std::size_t rem = lhs.size() - pos;
		const std::size_t len = ( count == std::string::npos || count > rem ) ? rem : count;
		return lhs.subspan( pos, len );
	}

	int svtoi( const std::span< const char >& view )
	{
		int result = 0;
		Q::sscanf( view, result );
		return result;
	}

	float svtof( const std::span< const char >& view )
	{
		float result = 0.f;
		Q::sscanf( view, result );
		return result;
	}
}
