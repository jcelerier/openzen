#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <stdlib.h>
#include <unistd.h>
#include "../BluetoothException.h"
#include "../BTSerialPortBinding.h"

#include "LibBluetooth.h"

extern "C"{
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <signal.h>
#include <termios.h>
#include <sys/poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <assert.h>

#include <bluetooth/rfcomm.h>
}

using namespace std;

struct bluetooth_data
{
	// Held shared while the descriptors are used, exclusively to change them
	std::shared_mutex mutex;
	// Set before Close() takes the mutex, so that no new read starts
	std::atomic_bool closing{true};

	int s = -1;
	int rep[2] = {-1, -1};

	void closeDescriptors()
	{
		for (int* fd : {&s, &rep[0], &rep[1]})
		{
			if (*fd != -1)
				close(*fd);
			*fd = -1;
		}
	}
};

BTSerialPortBinding *BTSerialPortBinding::Create(string address, int channelID)
{
	if (channelID <= 0)
		throw BluetoothException("ChannelID should be a positive int value");

	return new BTSerialPortBinding(address, channelID);
}

BTSerialPortBinding::BTSerialPortBinding(string address, int channelID)
	: address(address), channelID(channelID), data(new bluetooth_data())
{
}

BTSerialPortBinding::~BTSerialPortBinding()
{
	Close();
}

void BTSerialPortBinding::Connect()
{
	const auto& bt = zen::bluez::LibBluetooth::instance();
	if (!bt.available())
		throw BluetoothException("libbluetooth is not available");

	Close();

	std::unique_lock<std::shared_mutex> lock(data->mutex);

	// allocate the pipe that wakes the reader up
	if (pipe(data->rep) == -1)
	{
		string err("Cannot create pipe for reading - ");
		throw BluetoothException(err + strerror(errno));
	}

	int flags = fcntl(data->rep[0], F_GETFL, 0);
	fcntl(data->rep[0], F_SETFL, flags | O_NONBLOCK);

	struct sockaddr_rc addr = {
		0x00,
		{ { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 } },
		0x00
	};

	// allocate a socket
	data->s = socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM);
	if (data->s == -1)
	{
		string err("Cannot create socket - ");
		err += strerror(errno);
		data->closeDescriptors();
		throw BluetoothException(err);
	}

	// set the connection parameters (who to connect to)
	addr.rc_family = AF_BLUETOOTH;
	addr.rc_channel = (uint8_t)channelID;
	bt.str2ba(address.c_str(), &addr.rc_bdaddr);

	// connect to server
	int status = connect(data->s, (struct sockaddr *)&addr, sizeof(addr));
	int sock_flags = fcntl(data->s, F_GETFL, 0);
	fcntl(data->s, F_SETFL, sock_flags | O_NONBLOCK);

	if (status != 0)
	{
		data->closeDescriptors();
		throw BluetoothException("Cannot connect");
	}

	data->closing = false;
}

void BTSerialPortBinding::Close()
{
	if (!data->closing.exchange(true))
	{
		// Wake up a pending Read(): it releases the mutex, then the descriptors
		// can be closed. The pipe is open: only the call that set closing gets here.
		// we don't care about the return value at this point
		// tell the compiler so there is no unused return warning
		[[maybe_unused]] auto ret = write(data->rep[1], "close", (strlen("close") + 1));

		std::unique_lock<std::shared_mutex> lock(data->mutex);
		data->closeDescriptors();
	}
}

int BTSerialPortBinding::Read(char *buffer, int length)
{
	std::shared_lock<std::shared_mutex> lock(data->mutex);
	if (data->closing)
		throw BluetoothException("connection has been closed");

	if (buffer == nullptr)
		throw BluetoothException("buffer cannot be null");

	if (length == 0)
		return 0;

	struct pollfd fds[2] = {{data->s, POLLIN, 0}, {data->rep[0], POLLIN, 0}};
	int size = -1;

	if (poll(fds, 2, -1) >= 0)
	{
		if (fds[0].revents != 0)
			size = read(data->s, buffer, length);
		else // when no data is read from rfcomm the connection has been closed.
			size = 0;
	}

	if (size < 0)
		throw BluetoothException("Error reading from connection");

	return size;
}

void BTSerialPortBinding::Write(const char *buffer, int length)
{
	if (buffer == nullptr)
		throw BluetoothException("buffer cannot be null");

	if (length == 0)
		return;

	std::shared_lock<std::shared_mutex> lock(data->mutex);
	if (data->closing)
		throw BluetoothException("Attempting to write to a closed connection");

	if (write(data->s, buffer, length) != length)
		throw BluetoothException("Writing attempt was unsuccessful");
}

bool BTSerialPortBinding::IsDataAvailable()
{
	std::shared_lock<std::shared_mutex> lock(data->mutex);
	if (data->closing)
		return false;

	int count = 0;
	ioctl(data->s, FIONREAD, &count);
	return count > 0;
}
