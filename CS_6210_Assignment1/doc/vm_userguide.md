# How to access VM cluster for experiments?

**WARN: Please do not use shared VM cluster for development** -- Sometimes the process lasts as a zombie, dominating all machine resources and affecting the other students' processes.

* Using GT VPN and accessing machines by ``ssh``
    - For VPN client, you should check these [link 1](https://vpn.gatech.edu/global-protect/portal/portal.esp), [link 2](https://vpn.gatech.edu/global-protect/getsoftwarepage.esp).
	- There are five of them with hostnames: ``advos-0[1-5].cc.gatech.edu``.
	- Username and password: your GT account and password.
	- Reference command: ``$ ssh gburdell3@advos-03.cc.gatech.edu`` for accessing the third machine.

* Accessing any machine you want
	- The machines have independent storage: you need to copy files across them if you use other nodes.
	- Try not to crowd a single node: use another node if you find too many people on the current host.
		- Resource contention may make your experiment numbers unreliable.
		- Commands to check peers: ``who``, ``top``, etc.

* Don't leave zombie processes and large files on the machines -- we regularly clean them up, but if you run into a zombie process issue, please ping the TAs to clean it up.

