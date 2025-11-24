# PlacementEvent.msg
# Published when robot places or attempts to place an item

std_msgs/Header header
string object_type
uint8 drawer_id
bool success
string failure_reason