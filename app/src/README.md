Order of TODOs is the priority 

TODO:
Need to implment a more reach event from radar with multiple subscrition support. 
For example, bluetooth / enabled / disabled event, device reset event, device entered / exited config mode,
single / multiple tracking mode enabled,

Need to implement power control for radar with gpio pin that is used as an enable power switch to the radar.

Need a presence detector implementation, initially can be implemented with ld2410. It has a presence gpio that 
works like a PIR and be replaced with a PIR later. When someone is present turn on the radar power, when they are not
power it down with some logic.

Need to implmenet a better way for confriguring ld245x. 
If for some reason the enter configuration command is sent and confirmed,
but the exit configuration command is not sent or not confirmed then the radar will be softlocked.
Maybe the radar has a safety mechanism to exit on its own after some time if not maybe reattempt exit.

Need to consider a more strict error checking in ld2450 low level driver.

Need to consider improving association logic of target mgmt not simply based on proximity.
Maybe based on consecutive reports calculate velocity and predict next location.