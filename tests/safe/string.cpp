#include "core/safe/string.h"

#include <boost/test/unit_test.hpp>
#include <string_view>

namespace
{
	std::span< const char > span_lit( std::string_view sv )
	{
		return { sv.data(), sv.size() };
	}

	std::string_view to_sv( std::span< const char > s )
	{
		return { s.data(), s.size() };
	}
}

BOOST_AUTO_TEST_SUITE( safe )

BOOST_AUTO_TEST_SUITE( string )

BOOST_AUTO_TEST_CASE( literals )
{
	auto test = span_lit( "test" );
	auto foo = span_lit( "foo" );

	BOOST_CHECK_EQUAL( to_sv( test ), "test" );
	BOOST_CHECK_EQUAL( test.size(), 4u );

	BOOST_CHECK_EQUAL( to_sv( foo ), "foo" );
	BOOST_CHECK_EQUAL( foo.size(), 3u );
	BOOST_CHECK_NE( to_sv( test ), to_sv( foo ) );
}

BOOST_AUTO_TEST_CASE( stricmp )
{
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "hello" ), span_lit( "HELLO" ) ), Q::Ordering::EQ );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "aaa" ), span_lit( "aab" ) ), Q::Ordering::LT );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "aab" ), span_lit( "aaa" ) ), Q::Ordering::GT );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "AAA" ), span_lit( "aab" ) ), Q::Ordering::LT );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "AAA" ), span_lit( "aab" ) ), Q::Ordering::LT );
	// prefix is smaller
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "hello" ), span_lit( "hello world" ) ), Q::Ordering::LT );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "hello world" ), span_lit( "hello" ) ), Q::Ordering::GT );
	// edge case: empty strings
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "" ), span_lit( "" ) ), Q::Ordering::EQ );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "" ), span_lit( "a" ) ), Q::Ordering::LT );
	BOOST_CHECK_EQUAL( Q::stricmp( span_lit( "a" ), span_lit( "" ) ), Q::Ordering::GT );
}

BOOST_AUTO_TEST_CASE( substr )
{
	BOOST_CHECK_EQUAL( to_sv( Q::substr( span_lit( "Hello World" ), 6 ) ), "World" );
	BOOST_CHECK_EQUAL( to_sv( Q::substr( span_lit( "Hello World" ), 6, 100 ) ), "World" );
	BOOST_CHECK_EQUAL( to_sv( Q::substr( span_lit( "Hello World" ), 0, 5 ) ), "Hello" );
	BOOST_CHECK_EQUAL( to_sv( Q::substr( span_lit( "Hello my World!" ), 6, 2 ) ), "my" );
	BOOST_CHECK_THROW( Q::substr( span_lit( "Hello" ), 20 ), std::out_of_range );
}

BOOST_AUTO_TEST_CASE( svtoi )
{
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "" ) ), 0 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "asdf" ) ), 0 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "0" ) ), 0 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "1" ) ), 1 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "+1" ) ), 1 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "-1" ) ), -1 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "13foo" ) ), 13 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "    13" ) ), 13 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "13 27" ) ), 13 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "12345" ) ), 12345 );
	BOOST_CHECK_EQUAL( Q::svtoi( span_lit( "-12345" ) ), -12345 );
}

BOOST_AUTO_TEST_CASE( sscanf )
{
	{
		float x = -1, y = -1, z = -1;
		BOOST_CHECK_EQUAL( Q::sscanf( span_lit( "  42  13.37" ), x, y, z ), 2u );
		BOOST_CHECK_EQUAL( x, 42.f );
		BOOST_CHECK_CLOSE_FRACTION( y, 13.37f, 0.1f ); // within 0.1% of each other
		BOOST_CHECK_EQUAL( z, -1 );
	}
	// TODO String tests
}

BOOST_AUTO_TEST_SUITE_END() // string

BOOST_AUTO_TEST_SUITE_END() // safe
