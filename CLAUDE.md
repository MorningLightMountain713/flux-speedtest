## Goal

The goal of this project is to create a speedtest server / client architecture,
similar to how speedtest.net operates.

However, this project will use an approach similar to bittorrent, where we connect
to many (around 20) peers.

## Challenges

The main challenge is that we have a pool of 10000 peers, however we do not know
their capabilities. They may have slower download / upload than us.

## Implementation

The server will be written for NodeJS (Must support versions newer than 16.17.1)
using javascript. Both the server and client will be running on linux based systems.

The client implementation will be written in C14 C++.

## Key Details

The client and server will communicate over TCP sockets, with a simple yet efficient
control protocol, where the client can request random data in appropriate sized chunks
to maximize tcp throughput on the data plane socket.

The data plane and control plane will be separated on different tcp ports.

The data plane should send data on the raw socket, for maximum throughput, while the
control plane is used to enact the bittorrent adaptive features.

There will also be a client / server hello process, when the connection is initiated.

All clients will connect first, before any actual speedtesting takes place.

Speed testing will be done by aggregating the througput of all connections. It is important
to implement an algorithm to select the fastest peers to achieve the maximum possible throughput.

The aim is to determine the maximum line speed available for both uploads and downloads

We will need to employ techniques specific to bittorrent, for example optomistic choking.

Peers can be unavailable at any time, so appropriate connection timeouts and error handling
will need to be in place.

## Testing

* Write unit tests as you go, for every core functionality
* Use docker if needed for integration testing

## Out of scope

Assume that you will be given the peers to connect to. However for testing, you can use multiple
peers on localhost.

## Supporting information

* If you need to create a temp directory, do it in the root of the current project
* You are not to leave the root directory of the current project. You can create any subdirectories and files necessary

## Important information

It is imperative you return to the project root directory after EVERY task. Make sure
this is done.

It is imperative you keep track of the pid's you start, and only kills processes that
you start.
