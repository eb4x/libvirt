/*
 * networkobjupdatetest.c: Test live updates of network objects
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <config.h>

#include "testutils.h"
#include "virnetworkobj.h"

#define VIR_FROM_THIS VIR_FROM_NONE

static const char *networkxml =
    "<network>"
    "  <name>pool</name>"
    "  <uuid>81ff0d90-c91e-6742-64da-4a736edb9a9b</uuid>"
    "  <forward mode='passthrough'>"
    "    <interface dev='eth1'/>"
    "    <interface dev='eth2'/>"
    "    <interface dev='eth3'/>"
    "  </forward>"
    "</network>";

struct testInfo {
    unsigned int command; /* virNetworkUpdateCommand */
    unsigned int section; /* virNetworkUpdateSection */
    const char *xml;
    const char *expect;
    bool expectFailure;
};


static char *
testFormatConnections(virNetworkDef *def)
{
    g_auto(virBuffer) buf = VIR_BUFFER_INITIALIZER;
    size_t i;

    virBufferAsprintf(&buf, "%s=%d", def->name, def->connections);
    for (i = 0; i < def->forward.nifs; i++) {
        virBufferAsprintf(&buf, " %s=%d",
                          def->forward.ifs[i].device.dev,
                          def->forward.ifs[i].connections);
    }

    return virBufferContentAndReset(&buf);
}


/* Update a live network that has one guest on eth1 and one on eth3, and
 * check the connection counts afterwards. */
static int
testNetworkObjUpdate(const void *opaque)
{
    const struct testInfo *info = opaque;
    g_autoptr(virNetworkDef) def = NULL;
    g_autofree char *actual = NULL;
    virNetworkObjList *nets = NULL;
    virNetworkObj *obj = NULL;
    int rc;
    int ret = -1;

    if (!(def = virNetworkDefParse(networkxml, NULL, NULL, false)))
        return -1;

    def->connections = 2;
    def->forward.ifs[0].connections = 1;
    def->forward.ifs[2].connections = 1;

    if (!(nets = virNetworkObjListNew()))
        return -1;

    if (!(obj = virNetworkObjAssignDef(nets, def, VIR_NETWORK_OBJ_LIST_ADD_LIVE)))
        goto cleanup;
    def = NULL;
    virNetworkObjSetActive(obj, true);

    rc = virNetworkObjUpdate(obj, info->command, info->section, -1, info->xml,
                             NULL, VIR_NETWORK_UPDATE_AFFECT_LIVE);

    if (info->expectFailure) {
        if (rc == 0) {
            VIR_TEST_VERBOSE("update succeeded unexpectedly");
            goto cleanup;
        }
        virResetLastError();
    } else if (rc < 0) {
        goto cleanup;
    }

    actual = testFormatConnections(virNetworkObjGetDef(obj));
    if (virTestCompareToString(info->expect, actual) < 0)
        goto cleanup;

    ret = 0;

 cleanup:
    virNetworkObjEndAPI(&obj);
    virObjectUnref(nets);
    return ret;
}


static int
mymain(void)
{
    int ret = 0;

#define DO_TEST_FULL(name, command, section, xml, expect, expectFailure) \
    do { \
        const struct testInfo info = { \
            VIR_NETWORK_UPDATE_COMMAND_ ## command, \
            VIR_NETWORK_SECTION_ ## section, \
            xml, expect, expectFailure \
        }; \
        if (virTestRun("Network update " name, \
                       testNetworkObjUpdate, &info) < 0) \
            ret = -1; \
    } while (0)

#define DO_TEST(name, command, section, xml, expect) \
    DO_TEST_FULL(name, command, section, xml, expect, false)
#define DO_TEST_FAILURE(name, command, section, xml, expect) \
    DO_TEST_FULL(name, command, section, xml, expect, true)

    DO_TEST("add portgroup", ADD_LAST, PORTGROUP,
            "<portgroup name='test'/>",
            "pool=2 eth1=1 eth2=0 eth3=1");
    DO_TEST("add first interface", ADD_FIRST, FORWARD_INTERFACE,
            "<interface dev='eth0'/>",
            "pool=2 eth0=0 eth1=1 eth2=0 eth3=1");
    DO_TEST("delete unused interface", DELETE, FORWARD_INTERFACE,
            "<interface dev='eth2'/>",
            "pool=2 eth1=1 eth3=1");
    DO_TEST_FAILURE("delete interface in use", DELETE, FORWARD_INTERFACE,
                    "<interface dev='eth1'/>",
                    "pool=2 eth1=1 eth2=0 eth3=1");

    return ret == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

VIR_TEST_MAIN(mymain)
