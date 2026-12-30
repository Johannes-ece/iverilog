#ifndef IVL_splice_H
#define IVL_splice_H
/*
 * Copyright (c) 2026 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

/*
 * A port of a gate level netlist is a scalar net that only hands the
 * value of its one driver on. After the start of the simulation the
 * driver can send straight to the receivers of such a net, in the same
 * order. The net is then left out, and takes its value from the driver
 * when it is asked for it. Anything else that concerns the net or the
 * connection puts the net back first.
 */

# include  "vvp_net.h"

// The number of nets that are left out.
extern unsigned long vvp_spliced_count;
// Time steps until the next search for nets to leave out, or 0.
extern unsigned vvp_splice_countdown;

extern void vvp_splice_add_net(vvp_net_t*net);
// Count down to a search. This is called when the time advances.
extern void vvp_splice_step(void);
// Put back the net, or the nets behind it.
extern void vvp_unsplice(vvp_net_t*net);
// Can net read its value from root while root only notes its edges?
extern bool vvp_quiet_can_read(const vvp_net_t*root, const vvp_net_t*net, vvp_bit4_t value);
// Put back all nets. This is needed before the connections between nets
// are inspected or changed.
extern void vvp_unsplice_all(void);

#endif /* IVL_splice_H */
