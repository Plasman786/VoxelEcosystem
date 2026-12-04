#pragma once

#if __has_include(<asio.hpp>)
#include <asio.hpp>
#include <system_error>
namespace voxel_network { namespace asio = ::asio; using AsioErrorCode = std::error_code; }
#define VOXEL_NETWORK_STANDALONE_ASIO 1
#elif __has_include(<boost/asio.hpp>)
#include <boost/asio.hpp>
namespace voxel_network { namespace asio = ::boost::asio; using AsioErrorCode = ::boost::system::error_code; }
#define VOXEL_NETWORK_BOOST_ASIO_FALLBACK 1
#else
#error "Standalone Asio is required. Install libasio-dev (or provide Boost.Asio headers)."
#endif
