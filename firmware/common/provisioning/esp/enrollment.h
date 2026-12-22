/* Included in the native G1 owner. Copyright (c) 2026 Jonathan Yantis. MIT */
static r2_group_enrollment provision;
static void load_p1_group()
{
    std::memcpy(provision.group.psk,ptob_node.secret,sizeof provision.group.psk);
    provision.group.id=0; // Resolve the BLE mesh from local advertisements.
    provision.group.epoch=ptob_node.epoch;
    provision.identity=ptob_node.id;
    std::memcpy(provision.name,ptob_node.name,sizeof provision.name);
    provision.map_bound_us=40000;
}
