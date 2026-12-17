#include "stdafx.h"
#include "IPCClient.h"
#include "Localization.h"

#include <string>

static std::string LastErrorString(DWORD lastError)
{
	LPSTR buffer = nullptr;
	size_t size = FormatMessageA(
		FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL, lastError, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&buffer, 0, NULL
	);

	std::string message(buffer, size);
	LocalFree(buffer);
	return message;
}

IPCClient::~IPCClient()
{
	if (pipe && pipe != INVALID_HANDLE_VALUE)
		CloseHandle(pipe);
}

void IPCClient::Connect()
{
	LPTSTR pipeName = TEXT(SPACECALIBRATORNEXT_PIPE_NAME);

	WaitNamedPipe(pipeName, 1000);
	pipe = CreateFile(pipeName, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);

	if (pipe == INVALID_HANDLE_VALUE)
	{
		throw std::runtime_error(Tr(TextId::ErrDriverUnavailable));
	}

	DWORD mode = PIPE_READMODE_MESSAGE;
	if (!SetNamedPipeHandleState(pipe, &mode, 0, 0))
	{
		throw std::runtime_error(TrFormat(TextId::ErrSetPipeModeFmt, LastErrorString(GetLastError()).c_str()));
	}

	auto response = SendBlocking(protocol::Request(protocol::RequestHandshake));
	if (response.type != protocol::ResponseHandshake || response.protocol.version != protocol::Version)
	{
		throw std::runtime_error(TrFormat(
			TextId::ErrDriverVersionMismatchFmt,
			static_cast<int>(protocol::Version),
			static_cast<int>(response.protocol.version)));
	}
}

protocol::Response IPCClient::SendBlocking(const protocol::Request &request)
{
	Send(request);
	return Receive();
}

void IPCClient::Send(const protocol::Request &request)
{
	DWORD bytesWritten;
	BOOL success = WriteFile(pipe, &request, sizeof request, &bytesWritten, 0);
	if (!success)
	{
		throw std::runtime_error(TrFormat(TextId::ErrWriteIPCRequestFmt, LastErrorString(GetLastError()).c_str()));
	}
}

protocol::Response IPCClient::Receive()
{
	protocol::Response response(protocol::ResponseInvalid);
	DWORD bytesRead;

	BOOL success = ReadFile(pipe, &response, sizeof response, &bytesRead, 0);
	if (!success)
	{
		DWORD lastError = GetLastError();
		if (lastError != ERROR_MORE_DATA)
		{
			throw std::runtime_error(TrFormat(TextId::ErrReadIPCResponseFmt, LastErrorString(lastError).c_str()));
		}
	}

	if (bytesRead != sizeof response)
	{
		throw std::runtime_error(TrFormat(TextId::ErrInvalidIPCResponseSizeFmt, static_cast<unsigned int>(bytesRead)));
	}

	return response;
}
