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

# include  "splice.h"
# include  "vvp_net.h"
# include  "vvp_net_sig.h"
# include  "logic.h"
# include  "delay.h"
# include  <map>
# include  <cstdlib>
# include  <typeinfo>
# include  <vector>

unsigned long vvp_spliced_count = 0;
unsigned vvp_splice_countdown = 2;

static std::vector<vvp_net_t*> all_nets;
// The nets that are left out behind each driving net, in the order they
// were taken out.
static std::map<vvp_net_t*, std::vector<vvp_net_t*> > groups;
// Which driving net each net of a group belongs to.
static std::map<vvp_net_t*, vvp_net_t*> roots;
// Search again after a while for nets whose value was still on the way.
static unsigned searches_left = 3;

void vvp_splice_add_net(vvp_net_t*net)
{
      all_nets.push_back(net);
}

// The wire filter of a scalar net that can take part, or nil.
static vvp_wire_base* plain_wire(const vvp_net_t*net)
{
      vvp_net_fil_t*fil = net->fil;
      if (!fil || (typeid(*fil) != typeid(vvp_wire_vec4) &&
		   typeid(*fil) != typeid(vvp_wire_vec8)))
	    return 0;

      vvp_wire_base*wire = static_cast<vvp_wire_base*>(fil);
      return wire->can_splice() ? wire : 0;
}

// The net behind src that can be left out, or nil.
static vvp_net_t* find_port_net(vvp_net_t*src)
{
      vvp_net_ptr_t out = src->out_;
      vvp_net_t*net = out.ptr();
      if (!net || net == src || out.port() != 0 || !net->port[0].nil()
	  || !net->fun)
	    return 0;
      if (typeid(*net->fun) != typeid(vvp_fun_buft) &&
	  typeid(*net->fun) != typeid(vvp_fun_bufz))
	    return 0;

      vvp_wire_base*wire = plain_wire(net);
      if (!wire) return 0;

	// The driver must give the value that the net now has.
      vvp_scalar_t value;
      if (src->fil) {
	    vvp_wire_base*drive = plain_wire(src);
	    if (!drive) return 0;
	      // A driver with strengths may pass on a change of the
	      // strength only, which a net without them would stop.
	    if (typeid(*src->fil) == typeid(vvp_wire_vec8) &&
		typeid(*net->fil) == typeid(vvp_wire_vec4))
		  return 0;
	    value = drive->scalar_value(0);
      } else {
	    if (!src->fun || typeid(*src->fun) != typeid(vvp_fun_intermodpath))
		  return 0;
	    vvp_fun_intermodpath*path
		  = static_cast<vvp_fun_intermodpath*>(src->fun);
	    if (!path->output_scalar(value)) return 0;
      }
      if (!wire->splice_value_matches(value)) return 0;

      return net;
}

static void set_filtered(vvp_net_t*src, bool flag)
{
      if (!src->fil)
	    static_cast<vvp_fun_intermodpath*>(src->fun)->set_filtered(flag);
}

/*
 * The root must be a net that ends this before anything else concerns it,
 * and the value has to be the same with strengths.
 */
bool vvp_quiet_can_read(const vvp_net_t*root, const vvp_net_t*net, vvp_bit4_t value)
{
      const vvp_wire_base*wire = plain_wire(net);
      const vvp_scalar_t strong (value, 6, 6);
      if (!wire || wire->splice_root() || !wire->splice_value_matches(strong)) return false;

      vvp_scalar_t now;
      if (!root->fil) {
	    if (!root->fun || typeid(*root->fun) != typeid(vvp_fun_intermodpath))
		  return false;
	    return static_cast<const vvp_fun_intermodpath*>(root->fun)->output_scalar(now)
		  && now.eeq(strong);
      }

	// A net that others are left out behind has the hooks for the end.
      const vvp_wire_base*drive = plain_wire(root);
      return drive && drive->splice_root() == root
	    && typeid(*root->fil) == typeid(vvp_wire_vec4)
	    && drive->scalar_value(0).eeq(strong);
}

static void splice_nets()
{
      vvp_quiet_end_all();
      for (vvp_net_t*src : all_nets) {
	      // A net that is left out drives nothing.
	    auto pos = roots.find(src);
	    if (pos != roots.end() && pos->second != src) continue;

	    while (vvp_net_t*net = find_port_net(src)) {
		  if (groups.count(net)) vvp_unsplice(net);
		  groups[src].push_back(net);
		  roots[src] = src;
		  roots[net] = src;
		  if (src->fil)
			static_cast<vvp_wire_base*>(src->fil)->begin_splice(src, false);
		  set_filtered(src, true);
		  static_cast<vvp_wire_base*>(net->fil)->begin_splice(src, true);
		  src->out_ = net->out_;
		  src->fanout_replaced();
		  vvp_spliced_count += 1;
	    }
      }
}

void vvp_splice_step(void)
{
      if (--vvp_splice_countdown > 0) return;

      splice_nets();
      if (--searches_left > 0)
	    vvp_splice_countdown = searches_left == 2 ? 100 : 10000;
}

static void unsplice_group(vvp_net_t*src)
{
      auto pos = groups.find(src);
      if (pos == groups.end()) return;

	// Only the driving net was changed, the others still lead to
	// each other.
      std::vector<vvp_net_t*> nets;
      nets.swap(pos->second);
      groups.erase(pos);
      roots.erase(src);

      src->out_ = vvp_net_ptr_t(nets[0], 0);
      src->fanout_changed();
      set_filtered(src, false);
      if (src->fil)
	    static_cast<vvp_wire_base*>(src->fil)->end_splice();

      for (vvp_net_t*net : nets) {
	    static_cast<vvp_wire_base*>(net->fil)->end_splice();
	    roots.erase(net);
	    vvp_spliced_count -= 1;
      }
}

void vvp_unsplice(vvp_net_t*net)
{
      net->quiet_end();
      if (const vvp_wire_base*wire = dynamic_cast<const vvp_wire_base*>(net->fil))
	    if (vvp_net_t*root = wire->splice_root()) root->quiet_end();

      auto pos = roots.find(net);
      if (pos != roots.end()) unsplice_group(pos->second);
}

void vvp_unsplice_all(void)
{
      vvp_quiet_end_all();
      if (groups.empty()) return;

      while (!groups.empty())
	    unsplice_group(groups.begin()->first);

	// Look again once the change of the connections is done.
      searches_left = 3;
      vvp_splice_countdown = 2;
}
