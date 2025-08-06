Code for a speedtesting server and client has been written in this project folder.

A previous iteration of Claude has come up with information in the claude-code-storage/claude-instance-1. Read this reports and plan and get familiar with the project.

During the build, it was relized that some information may have been left out, that could
impact the overall solution.

* The client is responsible for managing connections to servers. The servers do
not have any understanding of the pool of peers - only a client knows this.
* The servers are essentially dumb - they only keep track of who is connected and measure
the upload speed and report this back to the client.
* The peer pool is provided by an external source. The client just needs to have the
ability to add multiple peers in one call, the peer information consists of an ip address,
and a port.

Using this knowledge, and the current state of the TODO.md file, determine if changes
need to be made to the structure of the client and server, and come up with a full
implementation plan to undertake the work.
