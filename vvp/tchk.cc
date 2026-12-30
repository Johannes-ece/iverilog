/*
 * Copyright (c) 2023-2026 Stephen Williams (steve@icarus.com)
 * Copyright (c) 2023 Leo Moser (leo.moser@pm.me)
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

# include "tchk.h"
# include "compile.h"
# include "schedule.h"
# include "splice.h"
# include "vpi_priv.h"
# include "vvp_net_sig.h"
# include <algorithm>
# include <cmath>
# include <cstdint>
# include <cstring>
# include <map>
# include <set>
# include <utility>

bool vpip_tchk_delay_to_ticks(double value, const __vpiScope* scope,
                               vvp_time64_t& ticks)
{
      if (!scope || !std::isfinite(value) || value < 0) return false;
      int local_shift = scope->time_units - scope->time_precision;
      int global_shift = scope->time_precision - vpip_get_time_precision();
      if (local_shift < 0 || global_shift < 0) return false;
      double scaled = value * pow(10.0, local_shift);
      if (!std::isfinite(scaled)) return false;
      // Match the ordinary module-delay rounding before checking overflow.
      double rounded = floor(scaled + 0.5);
      long double total = (long double) rounded * powl(10.0L, global_shift);
      if (!std::isfinite(total) ||
          total >= ldexpl(1.0L, 64))
            return false;
      ticks = vpip_scaled_real_to_time64(value, scope);
      return true;
}

/* The extended argument -notimingchecks on the vvp command line turns the
 * timing checks off for the whole run. No check is evaluated, so no
 * violation is reported, no notifier toggles and no violation callback is
 * made. Delayed reference and data signals keep their delays, so a model
 * behaves the same with and without the flag. */
static bool timing_checks_off()
{
      static int off = -1;
      if (off < 0) {
            off = 0;
            s_vpi_vlog_info info;
            if (vpi_get_vlog_info(&info)) {
                  for (int idx = 0; idx < info.argc; idx += 1) {
                        if (strcmp(info.argv[idx], "-notimingchecks") == 0)
                              off = 1;
                  }
            }
      }
      return off != 0;
}

// Sample the current scalar directly at a physical reference delivery. A
// separately cached condition input would depend on fanout delivery order when
// the condition aliases the reference, and condition changes are not events.
static bool timing_condition_satisfied(vpiHandle condition, unsigned code)
{
      if (!condition) return true;
      s_vpi_value value;
      value.format = vpiScalarVal;
      vpi_get_value(condition, &value);
      // Codes 2 and 3 also admit X/Z. Against a known bit, case inequality
      // is true for X/Z, and a logical comparison yields X and qualifies.
      if (code >= 2 && (value.value.scalar == vpiX || value.value.scalar == vpiZ))
            return true;
      return value.value.scalar == ((code & 1) ? vpi1 : vpi0);
}

unsigned tchk_settings_version = 1;

static_assert(sizeof(vvp_fun_tchk_paired) <= 64, "takes more than a cache line");

vvp_fun_tchk_paired::vvp_fun_tchk_paired(int reference_edge, int data_edge)
: made_for_(0), simple_(false), listens_{false, false, false, false},
  include_zero_(false), reference_edge_(reference_edge), data_edge_(data_edge),
  have_reference_(false), have_data_(false), previous_{BIT4_X, BIT4_X},
  reference_time_(0), data_time_(0), before_(0), after_(0)
{
}

bool vvp_fun_tchk_paired::quiet_check_(unsigned port, unsigned role,
                                       vvp_quiet_clock_s&quiet) const
{
      if (made_for_ != tchk_settings_version || !simple_) return false;
      if (!listens_[port]) return true;
      if (previous_[role] != quiet.value) return false;
      // The times of the other terminal do not change before the end.
      if (role == 0) {
            if (have_data_) quiet.safe_time = std::max(quiet.safe_time, data_time_ + before_);
      } else {
            if (have_reference_) quiet.safe_time = std::max(quiet.safe_time, reference_time_ + after_);
      }
      return true;
}

void vvp_fun_tchk_paired::quiet_end_(unsigned port, unsigned role,
                                     const vvp_quiet_clock_s&quiet)
{
      if (!listens_[port]) return;
      previous_[role] = static_cast<vvp_bit4_t>(quiet.value);
      const int want = role ? data_edge_ : reference_edge_;
      vvp_time64_t&time = role ? data_time_ : reference_time_;
      bool&have = role ? have_data_ : have_reference_;
      if (quiet.pos_seen && want >= 0) {
            time = have ? std::max(time, quiet.pos_time) : quiet.pos_time;
            have = true;
      }
      if (quiet.neg_seen && want <= 0) {
            time = have ? std::max(time, quiet.neg_time) : quiet.neg_time;
            have = true;
      }
}

static inline unsigned recrem_role(unsigned port) { return port & 1; }
static inline unsigned setuphold_role(unsigned port) { return port == 1 || port == 2; }

bool vvp_fun_tchk_recrem::quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet)
{
      if (quiet_ || quiet_try_ == vvp_quiet_try) return false;
      quiet_try_ = vvp_quiet_try;
      return quiet_check_(port.port(), recrem_role(port.port()), quiet);
}

void vvp_fun_tchk_recrem::quiet_begin(vvp_net_ptr_t, const vvp_quiet_clock_s&quiet)
{
      quiet_ = quiet.net;
      made_for_ = 0;
}

void vvp_fun_tchk_recrem::quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet)
{
      quiet_ = nullptr;
      quiet_end_(port.port(), recrem_role(port.port()), quiet);
}

bool vvp_fun_tchk_setuphold::quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet)
{
      if (quiet_ || quiet_try_ == vvp_quiet_try) return false;
      quiet_try_ = vvp_quiet_try;
      return quiet_check_(port.port(), setuphold_role(port.port()), quiet);
}

void vvp_fun_tchk_setuphold::quiet_begin(vvp_net_ptr_t, const vvp_quiet_clock_s&quiet)
{
      quiet_ = quiet.net;
      made_for_ = 0;
}

void vvp_fun_tchk_setuphold::quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet)
{
      quiet_ = nullptr;
      quiet_end_(port.port(), setuphold_role(port.port()), quiet);
}

vvp_fun_tchk_width::vvp_fun_tchk_width(int start_edge,
                                      vvp_time64_t limit,
                                      vvp_time64_t threshold,
                                      unsigned condition_code)
: mode_(UNKNOWN), have_opening_(false), start_edge_(start_edge),
  close_edge_(start_edge == 1 ? -1 : 1), previous_(BIT4_X),
  condition_code_(condition_code), limit_(limit), threshold_(threshold),
  opening_time_(0), vpi_tchk(nullptr)
{
      assert(start_edge == 1 || start_edge == -1);
}

void vvp_fun_tchk_width::recv_vec4(vvp_net_ptr_t port,
                                  const vvp_vector4_t& value, vvp_context_t)
{
      assert(port.port() <= 1 && value.size() == 1);
      if (mode_ == UNKNOWN)
            mode_ = timing_checks_off() ? OFF : vpi_tchk->condition_ ? CONDITIONAL : SIMPLE;
      if (mode_ == OFF) return;
      if (!accepts_input(port)) return;
      int transition = edge(previous_, value.value(0));
      previous_ = value.value(0);
      if (mode_ == CONDITIONAL &&
          !timing_condition_satisfied(vpi_tchk->condition_, condition_code_))
            return;
      if (transition == start_edge_) {
            opening_time_ = schedule_simtime();
            have_opening_ = true;
      } else if ((transition == close_edge_) && have_opening_) {
            vvp_time64_t now = schedule_simtime();
            vvp_time64_t width = now - opening_time_;
            if (threshold_ < width && width < limit_)
                  violation(now, width);
      }
}

bool vvp_fun_tchk_width::quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet)
{
      if (mode_ == OFF) return true;
      if (mode_ != SIMPLE) return false;
      if (!accepts_input(port)) return true;
      if (previous_ != quiet.value || !have_opening_ || limit_ > UINT32_MAX) return false;
      const uint32_t limit = limit_;
      if (start_edge_ == 1) {
            quiet.pos_time = std::max(quiet.pos_time, opening_time_);
            quiet.min_high = std::max(quiet.min_high, limit);
      } else {
            quiet.neg_time = std::max(quiet.neg_time, opening_time_);
            quiet.min_low = std::max(quiet.min_low, limit);
      }
      return true;
}

void vvp_fun_tchk_width::quiet_begin(vvp_net_ptr_t, const vvp_quiet_clock_s&)
{
}

void vvp_fun_tchk_width::quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet)
{
      if (mode_ == OFF || !accepts_input(port)) return;
      previous_ = static_cast<vvp_bit4_t>(quiet.value);
      if (start_edge_ == 1 ? quiet.pos_seen : quiet.neg_seen)
            opening_time_ = start_edge_ == 1 ? quiet.pos_time : quiet.neg_time;
}

/* Timing checks deliver the declared notifier and actual timing callback.
 * Retain #999's notifier convention without making a notifier mandatory. */
static void notify_timing_violation(vpiHandle check, vpiHandle notifier_handle)
{
      if (notifier_handle) {
            __vpiSignal* notifier = dynamic_cast<__vpiSignal*>(notifier_handle);
            assert(notifier);
            vvp_signal_value* signal =
                  dynamic_cast<vvp_signal_value*>(notifier->node->fil);
            assert(signal);
            vvp_vector4_t old;
            signal->vec4_value(old);
            assert(old.size() == 1);
            // A Z notifier does not toggle, but must not suppress the callback.
            if (old.value(0) != BIT4_Z) {
                  vvp_bit4_t next = old.value(0) == BIT4_1 ? BIT4_0 : BIT4_1;
                  vvp_send_vec4(vvp_net_ptr_t(notifier->node, 0),
                                vvp_vector4_t(1, next), nullptr);
            }
      }
      vpip_tchk_violation(check);
}

void vvp_fun_tchk_width::violation(vvp_time64_t now, vvp_time64_t width)
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      __vpiScope* scope = vpi_tchk->scope_;
      vpi_printf("Timing violation: $width at %.15g (module units), "
                 "width=%g limit=%g threshold=%g, %s:%u, scope=%s\n",
                 vpip_time_to_scaled_real(now, scope),
                 vpip_time_to_scaled_real(width, scope),
                 vpip_time_to_scaled_real(limit_, scope),
                 vpip_time_to_scaled_real(threshold_, scope),
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, scope));

      notify_timing_violation(vpi_tchk, vpi_tchk->notifier_);
}

vvp_fun_tchk_period::vvp_fun_tchk_period(int reference_edge, vvp_time64_t limit,
                                        unsigned condition_code)
: vpi_tchk(nullptr), previous_(BIT4_X), condition_code_(condition_code),
  reference_edge_(reference_edge),
  limit_(limit), reference_time_(0), have_reference_(false)
{
      assert(reference_edge == 1 || reference_edge == -1);
}

void vvp_fun_tchk_period::recv_vec4(vvp_net_ptr_t port,
                                   const vvp_vector4_t& value, vvp_context_t)
{
      assert(port.port() <= 1 && value.size() == 1);
      if (timing_checks_off()) return;
      if (!accepts_input(port)) return;
      int transition = edge(previous_, value.value(0));
      previous_ = value.value(0);
      if (transition != reference_edge_ ||
          !timing_condition_satisfied(vpi_tchk->condition_, condition_code_))
            return;

      vvp_time64_t now = schedule_simtime();
      if (have_reference_) {
            vvp_time64_t period = now - reference_time_;
            if (period < limit_) violation(now, period);
      }
      reference_time_ = now;
      have_reference_ = true;
}

void vvp_fun_tchk_period::violation(vvp_time64_t now, vvp_time64_t period)
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      __vpiScope* scope = vpi_tchk->scope_;
      vpi_printf("Timing violation: $period at %.15g (module units), "
                 "period=%g limit=%g, %s:%u, scope=%s\n",
                 vpip_time_to_scaled_real(now, scope),
                 vpip_time_to_scaled_real(period, scope),
                 vpip_time_to_scaled_real(limit_, scope),
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, scope));
      notify_timing_violation(vpi_tchk, vpi_tchk->notifier_);
}


vvp_fun_tchk_two_event::vvp_fun_tchk_two_event(int kind, int reference_edge,
                                              int data_edge,
                                              vvp_time64_t limit,
                                              unsigned reference_condition_value,
                                              unsigned data_condition_value)
: vpi_tchk(nullptr), kind_(kind), previous_{BIT4_X, BIT4_X},
  condition_values_{reference_condition_value, data_condition_value},
  reference_edge_(reference_edge), data_edge_(data_edge), limit_(limit),
  timestamp_(0), have_timestamp_(false)
{
      assert(kind == vpiSetup || kind == vpiHold ||
             kind == vpiRecovery || kind == vpiRemoval);
      assert(reference_edge >= -1 && reference_edge <= 1);
      assert(data_edge >= -1 && data_edge <= 1);
      assert(reference_condition_value <= 1 && data_condition_value <= 1);
}

/*
 * For negative limits a check looks at delayed copies of its signals, and
 * its message has the interval and limit that hold there. Add what they
 * correspond to at the pins of the cell, with the limits as annotated, to
 * compare with the SDF file, a waveform or another simulator. The times are
 * those of the delayed events, and the limits are positive magnitudes.
 */
static void report_pin_times(__vpiScope*scope, const char*reference_name,
			     vvp_time64_t reference_time, vvp_time64_t reference_shift,
			     const char*data_name,
			     vvp_time64_t data_time, vvp_time64_t data_shift,
			     const char*first_name, vvp_time64_t first, bool first_negative,
			     const char*second_name, vvp_time64_t second, bool second_negative)
{
      if (reference_shift == data_shift) return;
      vpi_printf("    at the pins: %s at %.15g, %s at %.15g, limits %s=%s%g %s=%s%g\n",
		 reference_name,
		 vpip_time_to_scaled_real(reference_time - reference_shift, scope),
		 data_name, vpip_time_to_scaled_real(data_time - data_shift, scope),
		 first_name, first_negative ? "-" : "",
		 vpip_time_to_scaled_real(first, scope),
		 second_name, second_negative ? "-" : "",
		 vpip_time_to_scaled_real(second, scope));
}

// Qualifiers do not have event inputs. Read the scalar at the physical event,
// avoiding a separately cached condition whose value would depend on fanout
// order when the qualifier aliases a terminal.
static bool two_event_condition_satisfied(vpiHandle condition, unsigned wanted)
{
      if (!condition) return true;
      s_vpi_value value;
      value.format = vpiScalarVal;
      vpi_get_value(condition, &value);
      return value.value.scalar == (wanted ? vpi1 : vpi0);
}

const char* vvp_fun_tchk_two_event::name() const
{
      switch (kind_) {
          case vpiSetup: return "setup";
          case vpiHold: return "hold";
          case vpiRecovery: return "recovery";
          case vpiRemoval: return "removal";
          default: assert(0); return "unknown";
      }
}

static bool tchk_event_matches(int selected_edge, vvp_bit4_t before,
                               vvp_bit4_t after)
{
      if (before == after) return false;
      return selected_edge == 0 || edge(before, after) == selected_edge;
}

/*
 * An edge at the pin of an exact check. It takes effect with the delay of
 * its signal, after the cell has seen the delayed values of the same time.
 * Otherwise the cell could overwrite the x that a notifier makes.
 */
template <class T> struct tchk_exact_edge_s : public vvp_gen_event_s {
      tchk_exact_edge_s(T*c, bool r, bool l) : check(c), reference(r), last(l) { }
      void run_run() override
      {
	    if (last) check->exact_event(reference);
	    else schedule_generic(new tchk_exact_edge_s(check, reference, true),
				  0, false, true, true);
      }
      T*check;
      bool reference, last;
};

template <class T> static void schedule_exact_edge(T*check, bool reference, vvp_time64_t delay)
{
      schedule_generic(new tchk_exact_edge_s<T>(check, reference, false),
		       delay, false, true, true);
}

void tchk_signal_pair::lookup_(__vpiHandle*reference_handle, __vpiHandle*data_handle)
{
      reference = dynamic_cast<__vpiSignal*>(reference_handle);
      data = dynamic_cast<__vpiSignal*>(data_handle);
}

void vvp_fun_tchk_two_event::recv_vec4(vvp_net_ptr_t port,
                                       const vvp_vector4_t& value,
                                       vvp_context_t)
{
      assert(port.port() < 2 && vpi_tchk);
      if (timing_checks_off()) return;
      unsigned index = port.port();
      unsigned bit = index == 1 && data_bit_plus_one ? data_bit_plus_one - 1 : 0;
      assert((index == 1 && data_bit_plus_one) ? bit < value.size() : value.size() == 1);
      vvp_bit4_t next = value.value(bit);
      signals_.lookup(vpi_tchk->reference_, vpi_tchk->data_);
      __vpiSignal* reference = signals_.reference;
      __vpiSignal* data = signals_.data;
      assert(reference && (data || data_bit_plus_one));

      // If both terminals name the same signal, one physical delivery supplies
      // both roles. Do not let the duplicate fanout callbacks choose their order.
      if (data && reference->node == data->node) {
            if (index != 0) return;
            bool ref_event = tchk_event_matches(reference_edge_, previous_[0], next);
            bool data_event = tchk_event_matches(data_edge_, previous_[0], next);
            previous_[0] = previous_[1] = next;
            // Sample both roles before a comparison can change a notifier.
            ref_event = ref_event && two_event_condition_satisfied(
                  vpi_tchk->reference_condition_, condition_values_[0]);
            data_event = data_event && two_event_condition_satisfied(
                  vpi_tchk->data_condition_, condition_values_[1]);
            process_events(ref_event, data_event);
            return;
      }

      int selected_edge = index == 0 ? reference_edge_ : data_edge_;
      bool matched = tchk_event_matches(selected_edge, previous_[index], next);
      previous_[index] = next;
      vpiHandle condition = index == 0 ? vpi_tchk->reference_condition_
                                      : vpi_tchk->data_condition_;
      matched = matched && two_event_condition_satisfied(condition,
                                                         condition_values_[index]);
      if (matched) process_events(index == 0, index == 1);
}

void vvp_fun_tchk_two_event::process_events(bool reference_event, bool data_event)
{
      // SETUP and REMOVAL timestamp data, then check reference. HOLD and
      // RECOVERY timestamp reference, then check data. RR reference is the
      // asynchronous control; data is the clock, matching the HDL/VPI roles.
      bool timestamp_data = kind_ == vpiSetup || kind_ == vpiRemoval;
      bool timestamp_event = timestamp_data ? data_event : reference_event;
      bool timecheck_event = timestamp_data ? reference_event : data_event;
      vvp_time64_t now = schedule_simtime();
      if (timestamp_event) {
            timestamp_ = now;
            have_timestamp_ = true;
      }
      if (!timecheck_event || !have_timestamp_) return;

      vvp_time64_t interval = now - timestamp_;
      // SETUP/REMOVAL exclude zero; HOLD/RECOVERY include it. Upper equality
      // is safe for all four. Missing history is distinct from a real t=0 event.
      bool include_zero = kind_ == vpiHold || kind_ == vpiRecovery;
      if ((include_zero || interval != 0) && interval < limit_)
            violation(now, interval);
}

void vvp_fun_tchk_two_event::violation(vvp_time64_t now, vvp_time64_t interval)
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      __vpiScope* scope = vpi_tchk->scope_;
      vpi_printf("Timing violation: $%s at %.15g (module units), "
                 "interval=%g limit=%g, %s:%u, scope=%s\n",
                 name(),
                 vpip_time_to_scaled_real(now, scope),
                 vpip_time_to_scaled_real(interval, scope),
                 vpip_time_to_scaled_real(limit_, scope),
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, scope));
      notify_timing_violation(vpi_tchk, vpi_tchk->notifier_);
}


vvp_fun_tchk_recrem::vvp_fun_tchk_recrem(int reference_edge, int data_edge,
                                               vvp_time64_t recovery_limit,
                                               vvp_time64_t removal_limit,
                                               unsigned reference_condition_value,
                                               unsigned data_condition_value)
: vvp_fun_tchk_paired(reference_edge, data_edge), vpi_tchk(nullptr),
  condition_values_{reference_condition_value, data_condition_value},
  recovery_limit_(recovery_limit), removal_limit_(removal_limit)
{
      assert(reference_edge >= -1 && reference_edge <= 1);
      assert(data_edge >= -1 && data_edge <= 1);
      assert(reference_condition_value <= 1 && data_condition_value <= 1);
}

// After a clock shift c and a control shift a, the delivered REC/REM
// window is (REC + c - a, REM + a - c). Choose an interior tick.
static bool recrem_shifts(vvp_time64_t recovery, vvp_time64_t removal,
                          bool neg_recovery, bool neg_removal,
                          vvp_time64_t&clock, vvp_time64_t&control)
{
      if (neg_recovery == neg_removal) return false;
      const auto magnitude = neg_recovery ? recovery : removal;
      if (magnitude == UINT64_MAX) return false;
      const auto shift = magnitude + 1;
      if ((neg_recovery ? removal : recovery) <= shift) return false;
      clock = neg_recovery ? shift : 0;
      control = neg_removal ? shift : 0;
      return true;
}

static void select_delayed_port(vvp_net_t*stream, vvp_net_ptr_t target,
                                vvp_time64_t old_shift, vvp_time64_t new_shift)
{
      if (!old_shift && new_shift) stream->link(target);
      if (old_shift && !new_shift) stream->unlink(target);
}

// Both edges of a pulse use the same transport, so its limit is unchanged.
// Keep the declared VPI terminal and its condition on their original signals.
static void select_pulse_source(const std::vector<vvp_net_t*>& checks, vvp_net_t* delayed,
                                vvp_time64_t old_shift, vvp_time64_t new_shift)
{
      if (checks.empty() || bool(old_shift) == bool(new_shift)) return;
      // A qualifier can read a named delayed terminal on this same edge.
      // Deliver through the existing terminal fanout before sampling it.
      if (vvp_spliced_count) vvp_unsplice(delayed);
      auto*tail = &delayed->out_;
      delayed->fanout_changed();
      if (new_shift)
            while (!tail->nil())
                  tail = &tail->ptr()->port[tail->port()];
      for (auto*net : checks) {
            static_cast<vvp_fun_tchk_pulse*>(net->fun)->use_delayed_input = bool(new_shift);
            const vvp_net_ptr_t target(net, 1);
            if (new_shift) {
                  assert(net->port[1].nil());
                  *tail = target;
                  tail = &net->port[1];
            } else {
                  delayed->unlink(target);
            }
      }
}

void vvp_fun_tchk_recrem::set_group_shifts(const vvp_recrem_group& group,
                   vvp_time64_t clock, vvp_time64_t control, vvp_time64_t data, bool signed_rr)
{
      // A falling-clock group can move only the release. Its WIDTHs
      // follow that terminal without acquiring a second measurement port.
      if (data_edge_ == -1) {
            assert(!clock && group.raw_control);
            if (bool(control_shift_) != bool(control)) {
                  auto*old_source = control ? group.raw_control : group.control;
                  auto*new_source = control ? group.control : group.raw_control;
                  for (auto*width : group.control_pulses) {
                        vvp_net_ptr_t input(width, 0);
                        old_source->unlink(input);
                        new_source->link(input);
                  }
            }
      } else {
            select_pulse_source(group.clock_pulses, group.clock, clock_shift_, clock);
            select_pulse_source(group.control_pulses, group.control, control_shift_, control);
      }
      select_delayed_port(group.control, vvp_net_ptr_t(group.rr, 2), control_shift_, control);
      control_shift_ = static_cast<vvp_fun_tchk_delay*>(group.control->fun)->shift = control;
      if (data_edge_ == -1) return;

      // Only a rising-clock group can move the clock and both SH data edges.
      select_delayed_port(group.clock, vvp_net_ptr_t(group.rr, 3), clock_shift_, clock);
      for (auto*net : group.sh) {
            select_delayed_port(group.clock, vvp_net_ptr_t(net, 3), clock_shift_, clock);
            static_cast<vvp_fun_tchk_setuphold*>(net->fun)->reference_shift = clock;
      }
      clock_shift_ = static_cast<vvp_fun_tchk_delay*>(group.clock->fun)->shift = clock;
      auto*sh = static_cast<vvp_fun_tchk_setuphold*>(group.sh[0]->fun);
      sh->data_transport->shift = data;
      sh->data_transport->joint_recrem = signed_rr;
}

bool vvp_fun_tchk_recrem::joint_shifts(vvp_time64_t&clock, vvp_time64_t&control) const
{
      return recrem_shifts(recovery_limit_, removal_limit_, negative_recovery, negative_removal,
                           clock, control);
}

void vvp_fun_tchk_recrem::bind_joint(vvp_time64_t clock, vvp_time64_t control)
{
      clock_shift_ = clock;
      control_shift_ = control;
}

void vvp_fun_tchk_recrem::bind_startup_group(vvp_recrem_group group)
{
      assert(!startup_group_ && (data_edge_ == -1) == (group.raw_control != nullptr));
      startup_group_.reset(new vvp_recrem_group(std::move(group)));
      if (data_edge_ == -1) return;
      auto*sh = static_cast<vvp_fun_tchk_setuphold*>(startup_group_->sh[0]->fun);
      sh->data_transport->startup_recrem = this;
}

bool vvp_fun_tchk_recrem::can_change_shifts(vvp_time64_t next_data_shift) const
{
      assert(startup_group_);
      if (schedule_simtime() || have_reference_ || have_data_) return false;
      auto*sh = static_cast<vvp_fun_tchk_setuphold*>(startup_group_->sh[0]->fun);
      vvp_fun_tchk_delay*data = sh->data_transport;
      // An HDL negative HOLD may already have queued its initial X. Retain
      // that event: a future known value must not overtake it. Once data
      // has ever left X the named terminal may have observable history.
      if (data->data_delivered_or_queued_ && (!startup_group_->initial_data_x_due ||
          data->transport_started_ || data->last_raw_ != BIT4_X ||
          next_data_shift < startup_group_->initial_data_x_due)) return false;
      if (static_cast<vvp_fun_tchk_delay*>(startup_group_->clock->fun)->data_delivered_or_queued_ ||
          static_cast<vvp_fun_tchk_delay*>(startup_group_->control->fun)->data_delivered_or_queued_)
            return false;
      // A value-change callback can reenter the setter before the delivery
      // reaches this timing node. The raw value is already observable.
      for (auto*signal : {vpi_tchk->reference_, vpi_tchk->data_, sh->vpi_tchk->data_}) {
            s_vpi_value value = {};
            value.format = vpiScalarVal;
            vpi_get_value(signal, &value);
            if (value.value.scalar != vpiX) return false;
      }
      return true;
}

const char* vvp_fun_tchk_recrem::configure(tchk_limit recovery, tchk_limit removal, bool signed_request)
{
      if (static_signed()) return "cannot reannotate a statically signed RECREM";
      if (signed_request && !startup_group_) return "no compatible shared group for signed RECREM";
      if (signed_request || negative_recovery || negative_removal) {
            if (recovery.ticks == recovery_limit_ && removal.ticks == removal_limit_ &&
                recovery.negative == negative_recovery && removal.negative == negative_removal)
                  return nullptr;
            const bool falling = data_edge_ == -1;
            vvp_time64_t clock = 0, control = 0, relative = 0;
            // With no interior tick, remove the shifts on a rising clock.
            // Keep the signed limits for VPI reads and partial updates.
            const bool shifted = recrem_shifts(recovery.ticks, removal.ticks,
                                               recovery.negative, removal.negative, clock, control);
            if (falling) {
                  if (!shifted && (recovery.negative || removal.negative))
                        return "RECREM limits do not admit a positive delivered window";
                  if (clock) return "a falling RECREM clock cannot move";
            } else {
                  auto*sh = static_cast<vvp_fun_tchk_setuphold*>(startup_group_->sh[0]->fun);
                  if (sh->data_transport->relative_shift(nullptr, 0, 0, false, relative) ||
                      relative > UINT64_MAX - clock)
                        return "replacement limits do not fit the shared RECREM delays";
            }
            if (!can_change_shifts(relative + clock))
                  return falling ? "cannot change signed RECREM limits after terminal activity"
                                 : "cannot change signed RECREM after time or terminal activity";
            set_group_shifts(*startup_group_, clock, control, relative + clock, shifted);
      }
      recovery_limit_ = recovery.ticks;
      removal_limit_ = removal.ticks;
      negative_recovery = recovery.negative;
      negative_removal = removal.negative;
      return nullptr;
}

void vvp_fun_tchk_recrem::approximate_signed()
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      const auto approximate = [&](const char*role, tchk_setting<bool>&negative,
                                   tchk_setting<vvp_time64_t>&limit) {
            if (!negative) return;
            vpi_printf("%s:%u: sorry: incompatible shared delays for negative %s on "
                       "$recrem in %s; using zero.\n",
                       file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_, role,
                       vpi_get_str(vpiFullName, vpi_tchk->scope_));
            negative = false;
            limit = 0;
      };
      approximate("RECOVERY", negative_recovery, recovery_limit_);
      approximate("REMOVAL", negative_removal, removal_limit_);
}

vvp_time64_t vvp_fun_tchk_recrem::effective_recovery() const
{
      if (exact) return exact_clock_ + (negative_recovery ? -recovery_limit_ : recovery_limit_)
                        - exact_control_;
      if (negative_recovery)
            return clock_shift_ ? clock_shift_ - recovery_limit_ : 0;
      return recovery_limit_ - control_shift_;
}

vvp_time64_t vvp_fun_tchk_recrem::effective_removal() const
{
      if (exact) return exact_control_ + (negative_removal ? -removal_limit_ : removal_limit_)
                        - exact_clock_;
      if (negative_removal)
            return control_shift_ ? control_shift_ - removal_limit_ : 0;
      return removal_limit_ - clock_shift_;
}

void vvp_fun_tchk_recrem::update_simple_()
{
      made_for_ = tchk_settings_version;
      signals_.lookup(vpi_tchk->reference_, vpi_tchk->data_);
      simple_ = !exact && signals_.reference->node != signals_.data->node
            && !vpi_tchk->reference_condition_ && !vpi_tchk->data_condition_
            && !vpi_tchk->stamp_ && vpi_tchk->stamp_constant_
            && !vpi_tchk->enable_ && vpi_tchk->enable_constant_
            && !timing_checks_off();
      if (!simple_) return;
      listens_[0] = !control_shift_;
      listens_[1] = !clock_shift_;
      listens_[2] = listens_[3] = true;
      before_ = effective_removal();
      after_ = effective_recovery();
      include_zero_ = before_ != 0 && after_ != 0;
}

void vvp_fun_tchk_recrem::recv_vec4(vvp_net_ptr_t port,
                                       const vvp_vector4_t& value,
                                       vvp_context_t)
{
      if (made_for_ != tchk_settings_version) {
            if (quiet_) quiet_->quiet_end();
            update_simple_();
      }
      if (simple_) {
            const unsigned from = port.port();
            const unsigned role = from & 1;
            if (!listens_[from] || !simple_event_(role, value.value(0))) return;
            const vvp_time64_t now = schedule_simtime();
            if (role == 0) {
                  reference_time_ = now;
                  have_reference_ = true;
                  const vvp_time64_t interval = now - data_time_;
                  if (have_data_ && interval < before_ && (include_zero_ || interval))
                        violation(now, false, interval);
            } else {
                  data_time_ = now;
                  have_data_ = true;
                  const vvp_time64_t interval = now - reference_time_;
                  if (have_reference_ && interval < after_)
                        violation(now, true, interval);
            }
            return;
      }
      if (exact) {
            if (port.port() > 1 || timing_checks_off()) return;
            const unsigned which = port.port();
            const vvp_bit4_t before = previous_[which];
            previous_[which] = value.value(0);
            if (tchk_event_matches(which ? data_edge_ : reference_edge_,
                                   before, previous_[which]))
                  schedule_exact_edge(this, which == 0, which ? exact_clock_ : exact_control_);
            return;
      }
      assert(port.port() < 4 && value.size() == 1 && vpi_tchk);
      if (timing_checks_off()) return;
      unsigned index = port.port();
      if ((index == 0 && control_shift_) || (index == 1 && clock_shift_)) return;
      if (index >= 2) index -= 2;
      vvp_bit4_t next = value.value(0);
      signals_.lookup(vpi_tchk->reference_, vpi_tchk->data_);
      __vpiSignal* reference = signals_.reference;
      __vpiSignal* data = signals_.data;
      assert(reference && data);

      // As in the standalone checks, aliases name one physical delivery.
      // Combine both roles before notifying, not two duplicate fanout visits.
      if (!control_shift_ && !clock_shift_ && reference->node == data->node) {
            if (index != 0) return;
            bool ref_event = tchk_event_matches(reference_edge_, previous_[0], next);
            bool data_event = tchk_event_matches(data_edge_, previous_[0], next);
            previous_[0] = previous_[1] = next;
            // Sample both roles before a comparison can change a notifier.
            ref_event = ref_event && two_event_condition_satisfied(
                  vpi_tchk->reference_condition_, condition_values_[0]);
            data_event = data_event && two_event_condition_satisfied(
                  vpi_tchk->data_condition_, condition_values_[1]);
            process_events(ref_event, data_event);
            return;
      }

      int selected_edge = index == 0 ? reference_edge_ : data_edge_;
      bool matched = tchk_event_matches(selected_edge, previous_[index], next);
      previous_[index] = next;
      vpiHandle condition = index == 0 ? vpi_tchk->reference_condition_
                                      : vpi_tchk->data_condition_;
      matched = matched && two_event_condition_satisfied(condition,
                                                         condition_values_[index]);
      if (matched) process_events(index == 0, index == 1);
}

void vvp_fun_tchk_recrem::process_events(bool reference_event, bool data_event)
{
      vvp_time64_t now = schedule_simtime();
      bool stamp = vpi_tchk->stamp_constant_ && two_event_condition_satisfied(vpi_tchk->stamp_, 1);
      bool check = vpi_tchk->enable_constant_ && two_event_condition_satisfied(vpi_tchk->enable_, 1);
      if (stamp && reference_event) {
            reference_time_ = now;
            have_reference_ = true;
      }
      if (stamp && data_event) {
            data_time_ = now;
            have_data_ = true;
      }

      // With two positive limits, simultaneous events violate in either
      // order. With a zero limit, use the corresponding standalone window:
      // recovery includes zero; removal excludes it. Both-zero never fails.
      if (!check) return;

      const auto recovery = effective_recovery();
      const auto removal = effective_removal();
      bool recovery_violation = false;
      bool removal_violation = false;
      vvp_time64_t recovery_interval = 0, removal_interval = 0;
      if (data_event && have_reference_) {
            recovery_interval = now - reference_time_;
            recovery_violation = recovery_interval < recovery;
      }
      if (reference_event && have_data_) {
            removal_interval = now - data_time_;
            bool include_zero = recovery != 0 && removal != 0;
            removal_violation = (include_zero || removal_interval != 0)
                              && removal_interval < removal;
      }
      // A declaration produces one notification even when an aliased
      // delivery supplies both roles and violates both positive windows.
      if (recovery_violation || removal_violation)
            violation(now, recovery_violation,
                      recovery_violation ? recovery_interval : removal_interval);
}

void vvp_fun_tchk_recrem::violation(vvp_time64_t now, bool recovery,
                                       vvp_time64_t interval)
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      __vpiScope* scope = vpi_tchk->scope_;
      vpi_printf("Timing violation: $recrem %s at %.15g (module units), "
                 "interval=%g limit=%g, %s:%u, scope=%s\n",
                 recovery ? "recovery" : "removal",
                 vpip_time_to_scaled_real(now, scope),
                 vpip_time_to_scaled_real(interval, scope),
                 vpip_time_to_scaled_real(recovery ? effective_recovery() : effective_removal(), scope),
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, scope));
	// The clock is the data event of a $recrem.
      report_pin_times(scope, "control", recovery ? now - interval : now, exact ? exact_control_ : control_shift_,
		       "clock", recovery ? now : now - interval, exact ? exact_clock_ : clock_shift_,
		       "recovery", recovery_limit_, negative_recovery,
		       "removal", removal_limit_, negative_removal);
      notify_timing_violation(vpi_tchk, vpi_tchk->notifier_);
}


void vvp_fun_tchk_delay::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                                   vvp_context_t context)
{
      vvp_bit4_t next = value.value(0);
      if (exact_) {
            const vvp_bit4_t before = last_raw_;
            last_raw_ = next;
            data_delivered_or_queued_ = transport_started_ = true;
            if (before != next) recv_exact_(before, next);
            return;
      }
      if (next != last_raw_) {
            if (data_delivered_or_queued_ || shift) transport_started_ = true;
            last_raw_ = next;
      }
      // A non-X initialization can already have been observed at a named
      // terminal. Even an X is pending once it has been scheduled.
      data_delivered_or_queued_ |= next != BIT4_X || shift != 0;
      if (shift) {
            if (startup_recrem && next == BIT4_X && !transport_started_ && !schedule_simtime()) {
                  auto& due = startup_recrem->startup_group_->initial_data_x_due;
                  due = std::max<vvp_time64_t>(due, shift);
            }
            // Copy the value now. Do not reread the source when the event fires.
            schedule_propagate_vector(port.ptr(), shift, value);
      } else {
            port.ptr()->send_vec4(value, context);
      }
}

// Distance between the paired data and reference deliveries. A joint RR
// adds the same clock shift to both, leaving this SH window unchanged.
// Without a shift the output is another net with the same value.
bool vvp_fun_tchk_delay::quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet)
{
      vvp_net_t*net = port.ptr();
      net->quiet_end();
      if (exact_ || shift || net->fil || last_raw_ != quiet.value
          || !data_delivered_or_queued_ || !transport_started_) return false;
      for (vvp_net_ptr_t cur = net->out_ ; cur.ptr() ; cur = cur.ptr()->port[cur.port()])
            if (cur.ptr()->fun && !cur.ptr()->fun->quiet_check(cur, quiet)) return false;
      return true;
}

void vvp_fun_tchk_delay::quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet)
{
      for (vvp_net_ptr_t cur = port.ptr()->out_ ; cur.ptr() ; cur = cur.ptr()->port[cur.port()])
            if (cur.ptr()->fun) cur.ptr()->fun->quiet_begin(cur, quiet);
}

void vvp_fun_tchk_delay::quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet)
{
      last_raw_ = static_cast<vvp_bit4_t>(quiet.value);
      for (vvp_net_ptr_t cur = port.ptr()->out_ ; cur.ptr() ; cur = cur.ptr()->port[cur.port()])
            if (cur.ptr()->fun) cur.ptr()->fun->quiet_end(cur, quiet);
}

const char* vvp_fun_tchk_delay::relative_shift(const vvp_fun_tchk_setuphold* changed,
                           vvp_time64_t setup, vvp_time64_t hold, bool negative,
                           vvp_time64_t& next) const
{
      const char*refused = "incompatible or late signed SETUPHOLD update";
      next = 0;
      for (auto*check : checks) {
            const auto h = check == changed ? hold : check->hold_limit_;
            if (!(check == changed ? negative : check->negative_hold)) continue;
            // Use an interior tick, so zero-width and simultaneous-event
            // policies of nonnegative SETUPHOLD remain unchanged.
            if (h == UINT64_MAX || unsupported_consumer) return refused;
            next = std::max(next, h + 1);
      }
      if (next) {
            for (auto*check : checks) {
                  const auto s = check == changed ? setup : check->setup_limit_;
                  const auto h = check == changed ? hold : check->hold_limit_;
                  const bool neg = check == changed ? negative : check->negative_hold;
                  if (check->reference_shift && !joint_recrem) return refused;
                  if (!s && !h) continue; // disabled until a nonzero limit is applied
                  if (s <= next || (!neg && h > UINT64_MAX - next)) return refused;
            }
      }
      return nullptr;
}

const char* vvp_fun_tchk_delay::configure_initial()
{
      const char*error = configure(nullptr, 0, 0, false);
      if (!error) return nullptr;

      // A qualified negative HOLD previously kept its SETUP and ran with
      // zero HOLD. Preserve that fallback if the shared transport cannot
      // accommodate all consumers. Unqualified limits retain their checks.
      bool retry = false;
      for (auto*check : checks)
            retry |= check->approximate_qualified_hold();
      return retry ? configure(nullptr, 0, 0, false) : error;
}

const char* vvp_fun_tchk_delay::configure(const vvp_fun_tchk_setuphold*changed,
                                   vvp_time64_t setup, vvp_time64_t hold,
                                   bool negative)
{
      const char*refused = "incompatible or late signed SETUPHOLD update";
      if (startup_recrem && joint_recrem) {
            // RR may have been annotated before the corresponding SH slots.
            // Move only the paired data stream relative to the common clock.
            vvp_time64_t relative;
            if (const char*error = relative_shift(changed, setup, hold, negative, relative))
                  return error;
            if (relative > UINT64_MAX - changed->reference_shift) return refused;
            const auto next = relative + changed->reference_shift;
            if (next != shift) {
                  if (!startup_recrem->can_change_shifts(next)) return refused;
                  shift = next;
                  return nullptr;
            }
      }
      if (joint_recrem) {
            // The RR and its functional clock keep their assigned transport.
            // A replacement at time zero can use any window that fits those same
            // offsets, without moving the sibling's events.
            assert(changed && shift >= changed->reference_shift);
            const auto relative = shift - changed->reference_shift;
            if (!relative) return negative ? refused : nullptr;
            if ((setup || hold) && (setup <= relative ||
                (negative ? hold >= relative : hold > UINT64_MAX - relative)))
                  return "replacement limits do not fit the shared SETUPHOLD data shift";
            if (schedule_simtime() || transport_started_) return refused;
            for (const auto*check : checks)
                  if (check->have_reference_) return refused;
            return nullptr;
      }
      vvp_time64_t next;
      if (const char*error = relative_shift(changed, setup, hold, negative, next)) return error;
      bool deliver_initial_value = false;
      if (changed && (next || shift)) {
            if (next != shift && data_delivered_or_queued_) {
                  // Without a named delayed output, one initial binary value
                  // has only populated internal data history. It can still
                  // be delivered at the new shift before it gates any check.
                  if (has_named_terminal || shift || transport_started_ ||
                      (last_raw_ != BIT4_0 && last_raw_ != BIT4_1))
                        return "cannot change signed SETUPHOLD data shift after delivery or scheduling";
                  deliver_initial_value = true;
            }
            if (schedule_simtime() != 0 || transport_started_) return refused;
            for (const auto*check : checks)
                  if (check->have_reference_) return refused;
      }
      shift = next;
      if (deliver_initial_value) {
            for (auto*check : checks) {
                  check->have_data_ = false;
                  check->previous_[1] = BIT4_X;
            }
            schedule_propagate_vector(output_, shift, vvp_vector4_t(1, last_raw_));
      }
      return nullptr;
}

// A reference shift r translates the raw (setup, hold) window to
// (setup+r, hold-r). Keep both sides strictly positive, unless disabled.
static bool reference_limits_fit(vvp_time64_t r, vvp_time64_t setup,
                                 bool negative_setup, vvp_time64_t hold)
{
      // A one-sided zero SETUP preserves the existing same-slot event order;
      // moving the reference could convert that case into a safe endpoint.
      if (!setup) return !hold;
      return hold > r && (negative_setup ? setup < r : setup <= UINT64_MAX - r);
}

bool vvp_fun_tchk_setuphold::accepts_reference_shift(vvp_time64_t shift) const
{
      // The reference-only representation leaves this data source unshifted,
      // including when it feeds a check on a different clock.
      for (const auto*peer : data_transport->checks)
            if (peer->negative_hold) return false;
      return reference_limits_fit(shift, setup_limit_, negative_setup, hold_limit_);
}

bool vvp_fun_tchk_setuphold::joint_data_pair(const vvp_fun_tchk_setuphold& peer, bool falling_clock, bool startup) const
{
      const int clock_edge = falling_clock ? -1 : 1;
      return data_transport == peer.data_transport && reference_edge_ == clock_edge &&
             peer.reference_edge_ == clock_edge && data_edge_ != 0 && data_edge_ == -peer.data_edge_ &&
             !negative_setup && !peer.negative_setup &&
             (falling_clock || startup || (setup_limit_ && peer.setup_limit_ && hold_limit_ && peer.hold_limit_));
}

void vvp_fun_tchk_setuphold::approximate_negative_setup()
{
      if (!negative_setup) return;
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      vpi_printf("%s:%u: sorry: incompatible shared delayed-reference constraints on "
                 "$setuphold in %s; using zero for negative SETUP.\n",
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, vpi_tchk->scope_));
      negative_setup = false;
      setup_limit_ = 0;
}

bool vvp_fun_tchk_setuphold::approximate_qualified_hold()
{
      if (!negative_hold || !(vpi_tchk->reference_condition_ || vpi_tchk->data_condition_))
            return false;
      vpi_printf("%s:%u: sorry: negative $setuphold hold limit in %s "
                 "is incompatible with the shared data delay; using zero.\n",
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, vpi_tchk->scope_));
      negative_hold = false;
      hold_limit_ = 0;
      return true;
}

bool vvp_fun_tchk_setuphold::reference_annotation_open() const
{
      if (!annotatable_reference || annotatable_reference->delivered_or_queued() ||
          schedule_simtime() || have_reference_) return false;
      // A VPI callback can run during raw-clock fanout, before this
      // transport receives the same event. That transition is already visible.
      s_vpi_value raw_clock = {};
      raw_clock.format = vpiScalarVal;
      vpi_get_value(vpi_tchk->reference_, &raw_clock);
      return raw_clock.value.scalar == vpiX;
}

// Validate the proposed limits for every clock consumer before changing
// the source delay, either slot, or any link to the delivered-clock input.
const char* vvp_fun_tchk_delay::configure_reference(vvp_fun_tchk_setuphold*changed,
                              vvp_time64_t setup, vvp_time64_t hold, bool negative)
{
      if (!changed->reference_annotation_open())
            return "cannot change signed SETUPHOLD reference after time advances or clock delivery";

      vvp_time64_t magnitude = negative ? setup : 0;
      for (auto*net : reference_checks) {
            auto*peer = static_cast<vvp_fun_tchk_setuphold*>(net->fun);
            if (peer->have_reference_)
                  return "cannot change signed SETUPHOLD reference after time advances or clock delivery";
            if (peer != changed)
                  magnitude = std::max(magnitude, peer->negative_setup_magnitude());
      }
      if (magnitude == UINT64_MAX) return "unrepresentable signed SETUPHOLD reference shift";
      const auto next = magnitude ? magnitude + 1 : 0;
      if (next) {
            for (auto*net : reference_checks) {
                  auto*peer = static_cast<vvp_fun_tchk_setuphold*>(net->fun);
                  if (peer->data_transport->shift || (peer == changed
                      ? !reference_limits_fit(next, setup, negative, hold)
                      : !peer->accepts_reference_shift(next)))
                        return "replacement limits do not fit the shared SETUPHOLD reference shift";
            }
      }
      for (auto*net : reference_checks) {
            auto*peer = static_cast<vvp_fun_tchk_setuphold*>(net->fun);
            if (next && !shift) output_->link(vvp_net_ptr_t(net, 3));
            if (!next && shift) output_->unlink(vvp_net_ptr_t(net, 3));
            peer->reference_shift = next;
      }
      shift = next;
      return nullptr;
}

const char* vvp_fun_tchk_setuphold::configure(tchk_limit setup, tchk_limit hold)
{
      if (setup.negative || negative_setup) {
            if (!annotatable_reference || !has_edge_qualifiers() ||
                hold.negative || data_transport->shift)
                  return "no compatible shared clock for negative SETUP at annotation";
            if (setup.ticks == setup_limit_ && hold.ticks == hold_limit_ &&
                setup.negative == negative_setup)
                  return nullptr;
            if (const char*error = annotatable_reference->configure_reference(
                      this, setup.ticks, hold.ticks, setup.negative))
                  return error;
      } else {
            if (!data_transport->joint_recrem && reference_shift && (hold.negative ||
                !reference_limits_fit(reference_shift, setup.ticks, false, hold.ticks)))
                  return annotatable_reference ? "replacement limits do not fit the shared SETUPHOLD reference shift"
                                        : "replacement limits do not fit the static SETUPHOLD reference shift";
            if (const char*error = data_transport->configure(this, setup.ticks, hold.ticks, hold.negative))
                  return error;
      }
      setup_limit_ = setup.ticks;
      hold_limit_ = hold.ticks;
      negative_hold = hold.negative;
      negative_setup = setup.negative;
      return nullptr;
}

vvp_fun_tchk_setuphold::vvp_fun_tchk_setuphold(int reference_edge, int data_edge,
                                               vvp_time64_t setup_limit,
                                               vvp_time64_t hold_limit,
                                               unsigned reference_condition_value,
                                               unsigned data_condition_value)
: vvp_fun_tchk_paired(reference_edge, data_edge), vpi_tchk(nullptr),
  condition_values_{reference_condition_value, data_condition_value},
  setup_limit_(setup_limit), hold_limit_(hold_limit)
{
      assert(reference_edge >= -1 && reference_edge <= 1);
      assert(data_edge >= -1 && data_edge <= 1);
      assert(reference_condition_value <= 1 && data_condition_value <= 1);
}

void vvp_fun_tchk_setuphold::effective_window_(vvp_time64_t&setup, vvp_time64_t&hold) const
{
      if (clock_delay_() > data_delay_()) {
            const auto relative = clock_delay_() - data_delay_();
            setup = negative_setup ? relative - setup_limit_ : relative + setup_limit_;
            hold = hold_limit_ - relative;
      } else {
            const auto relative = data_delay_() - clock_delay_();
            setup = setup_limit_ - relative;
            hold = negative_hold ? relative - hold_limit_ : relative + hold_limit_;
      }
}

void vvp_fun_tchk_setuphold::update_simple_()
{
      made_for_ = tchk_settings_version;
      signals_.lookup(vpi_tchk->reference_, vpi_tchk->data_);
      simple_ = !exact && signals_.data && signals_.reference->node != signals_.data->node
            && !vpi_tchk->reference_condition_ && !vpi_tchk->data_condition_
            && !vpi_tchk->stamp_ && vpi_tchk->stamp_constant_
            && !vpi_tchk->enable_ && vpi_tchk->enable_constant_
            && !timing_checks_off();
      if (!simple_) return;
      listens_[0] = !reference_shift;
      listens_[1] = !data_transport->shift;
      listens_[2] = data_transport->shift != 0;
      listens_[3] = true;
      if (setup_limit_ || hold_limit_) effective_window_(before_, after_);
      else before_ = after_ = 0; // Never violated
      include_zero_ = before_ != 0 && after_ != 0;
}

void vvp_fun_tchk_setuphold::recv_vec4(vvp_net_ptr_t port,
                                       const vvp_vector4_t& value,
                                       vvp_context_t)
{
      if (made_for_ != tchk_settings_version) {
            if (quiet_) quiet_->quiet_end();
            update_simple_();
      }
      if (simple_) {
            const unsigned from = port.port();
            const unsigned role = from == 1 || from == 2;
            if (!listens_[from] || !simple_event_(role, value.value(0))) return;
            const vvp_time64_t now = schedule_simtime();
            if (role == 0) {
                  reference_time_ = now;
                  have_reference_ = true;
                  const vvp_time64_t interval = now - data_time_;
                  if (have_data_ && interval < before_ && (include_zero_ || interval))
                        violation(now, true, interval, before_);
            } else {
                  data_time_ = now;
                  have_data_ = true;
                  const vvp_time64_t interval = now - reference_time_;
                  if (have_reference_ && interval < after_)
                        violation(now, false, interval, after_);
            }
            return;
      }
      if (exact) {
            if (port.port() > 1 || timing_checks_off()) return;
            const unsigned which = port.port();
            const vvp_bit4_t before = previous_[which];
            previous_[which] = value.value(0);
            if (tchk_event_matches(which ? data_edge_ : reference_edge_,
                                   before, previous_[which]))
                  schedule_exact_edge(this, which == 0, which ? exact_data_ : exact_clock_);
            return;
      }
      assert(port.port() < 4 && value.size() == 1 && vpi_tchk);
      if (timing_checks_off()) return;
      unsigned index = port.port();
      if (index == 0 && reference_shift) return;
      if (index == 3) index = 0;
      if ((index == 2 && !data_transport->shift) ||
          (index == 1 && data_transport->shift)) return;
      if (index == 2) index = 1;
      vvp_bit4_t next = value.value(0);
      signals_.lookup(vpi_tchk->reference_, vpi_tchk->data_);
      __vpiSignal* reference = signals_.reference;
      __vpiSignal* data = signals_.data;
      assert(reference && data);

      // With zero transport an alias has one physical delivery for both
      // roles. A shifted event arrives separately even for tied raw ports.
      if (!reference_shift && !data_transport->shift && reference->node == data->node) {
            if (index != 0) return;
            bool ref_event = tchk_event_matches(reference_edge_, previous_[0], next);
            bool data_event = tchk_event_matches(data_edge_, previous_[0], next);
            previous_[0] = previous_[1] = next;
            // Sample both roles before a comparison can change a notifier.
            ref_event = ref_event && two_event_condition_satisfied(
                  vpi_tchk->reference_condition_, condition_values_[0]);
            data_event = data_event && two_event_condition_satisfied(
                  vpi_tchk->data_condition_, condition_values_[1]);
            process_events(ref_event, data_event);
            return;
      }

      int selected_edge = index == 0 ? reference_edge_ : data_edge_;
      bool matched = tchk_event_matches(selected_edge, previous_[index], next);
      previous_[index] = next;
      vpiHandle condition = index == 0 ? vpi_tchk->reference_condition_
                                      : vpi_tchk->data_condition_;
      matched = matched && two_event_condition_satisfied(condition,
                                                         condition_values_[index]);
      if (matched) process_events(index == 0, index == 1);
}

void vvp_fun_tchk_setuphold::process_events(bool reference_event, bool data_event)
{
      vvp_time64_t now = schedule_simtime();
      bool stamp = vpi_tchk->stamp_constant_ && two_event_condition_satisfied(vpi_tchk->stamp_, 1);
      bool check = vpi_tchk->enable_constant_ && two_event_condition_satisfied(vpi_tchk->enable_, 1);
      if (stamp && reference_event) {
            reference_time_ = now;
            have_reference_ = true;
      }
      if (stamp && data_event) {
            data_time_ = now;
            have_data_ = true;
      }

      if (!check) return;

      // With two positive limits, the combined check includes simultaneous
      // events in either order. With a zero side, retain the corresponding
      // standalone window; two zero limits therefore never violate.
      if (!setup_limit_ && !hold_limit_) return;
      vvp_time64_t setup, hold;
      effective_window_(setup, hold);
      bool setup_violation = false;
      bool hold_violation = false;
      vvp_time64_t setup_interval = 0, hold_interval = 0;
      if (reference_event && have_data_) {
            setup_interval = now - data_time_;
            bool include_zero = setup != 0 && hold != 0;
            setup_violation = (include_zero || setup_interval != 0)
                            && setup_interval < setup;
      }
      if (data_event && have_reference_) {
            hold_interval = now - reference_time_;
            hold_violation = hold_interval < hold;
      }
      // A declaration produces one notification even if a single aliased
      // delivery supplies both roles and lies in both positive windows.
      if (setup_violation || hold_violation)
            violation(now, setup_violation,
                      setup_violation ? setup_interval : hold_interval,
                      setup_violation ? setup : hold);
}

void vvp_fun_tchk_setuphold::violation(vvp_time64_t now, bool setup,
                                       vvp_time64_t interval, vvp_time64_t limit)
{
      assert(vpi_tchk && vpi_tchk->file_idx_ < file_names.size());
      __vpiScope* scope = vpi_tchk->scope_;
      vpi_printf("Timing violation: $setuphold %s at %.15g (module units), "
                 "interval=%g limit=%g, %s:%u, scope=%s\n",
                 setup ? "setup" : "hold",
                 vpip_time_to_scaled_real(now, scope),
                 vpip_time_to_scaled_real(interval, scope),
                 vpip_time_to_scaled_real(limit, scope),
                 file_names[vpi_tchk->file_idx_], vpi_tchk->lineno_,
                 vpi_get_str(vpiFullName, scope));
      report_pin_times(scope, "clock", setup ? now : now - interval, clock_delay_(),
		       "data", setup ? now - interval : now, data_delay_(),
		       "setup", setup_limit_, negative_setup,
		       "hold", hold_limit_, negative_hold);
      notify_timing_violation(vpi_tchk, vpi_tchk->notifier_);
}

struct tchk_exact_value_s : public vvp_gen_event_s {
      tchk_exact_value_s(vvp_fun_tchk_delay*s, vvp_bit4_t v, vvp_time64_t d)
      : stream(s), value(v), due(d) { }
      void run_run() override { if (stream) stream->deliver_exact(this); }

      vvp_fun_tchk_delay*stream; // nil if canceled
      const vvp_bit4_t value;
      const vvp_time64_t due;
};

struct vvp_fun_tchk_delay::exact_state {
      tchk_exact_delays delays;
      vvp_bit4_t delivered = BIT4_X;
      std::vector<tchk_exact_value_s*> pending; // In the order of time
};

vvp_fun_tchk_delay::vvp_fun_tchk_delay(vvp_net_t*output)
: output_(output)
{
}

vvp_fun_tchk_delay::~vvp_fun_tchk_delay()
{
}

bool vvp_fun_tchk_delay::can_set_exact() const
{
	// The value at the start of the simulation can already be delivered,
	// but nothing may still be on its way.
      return exact_ ? exact_->pending.empty() : !shift || !data_delivered_or_queued_;
}

void vvp_fun_tchk_delay::set_exact(const tchk_exact_delays&delays)
{
      if (!exact_) {
            exact_.reset(new exact_state);
            exact_->delivered = data_delivered_or_queued_ ? last_raw_ : BIT4_X;
      }
      exact_->delays = delays;
      shift = 0;
}

void vvp_fun_tchk_delay::recv_exact_(vvp_bit4_t before, vvp_bit4_t after)
{
      const vvp_time64_t delay = edge(before, after) < 0 ? exact_->delays.fall
                                                         : exact_->delays.rise;
      const vvp_time64_t due = schedule_simtime() + delay;

	// With different delays a value can overtake an earlier one, which
	// then never arrives.
      auto&pending = exact_->pending;
      while (!pending.empty() && pending.back()->due >= due) {
            pending.back()->stream = nullptr;
            pending.pop_back();
      }
      if (after == (pending.empty() ? exact_->delivered : pending.back()->value)) return;

      auto*event = new tchk_exact_value_s(this, after, due);
      pending.push_back(event);
      if (delay) {
            schedule_generic(event, delay, false, true, true);
      } else {
            deliver_exact(event);
            delete event;
      }
}

void vvp_fun_tchk_delay::deliver_exact(tchk_exact_value_s*event)
{
      auto&pending = exact_->pending;
      assert(!pending.empty() && pending.front() == event);
      pending.erase(pending.begin());
      exact_->delivered = event->value;
      output_->send_vec4(vvp_vector4_t(1, event->value), 0);
}

class tchk_exact_solver {
    public:
      const char* collect(__vpiScope*scope);
      const char* solve();
      void apply();

    private:
      typedef int64_t offset_t;
      static const offset_t NONE = INT64_MAX/4;

	// An offset to find, strictly between two bounds.
      struct range {
	    offset_t low = -NONE, high = NONE, value = 0;
	    void limit(tchk_limit before, tchk_limit after)
	    {
		  low = std::max(low, after.negative ? offset_t(after.ticks) : -offset_t(after.ticks));
		  high = std::min(high, before.negative ? -offset_t(before.ticks) : offset_t(before.ticks));
	    }
	      // Take the smallest offset inside the window. Nonnegative
	      // limits need none, even if no tick is inside.
	    bool choose()
	    {
		  value = 0;
		  if (low < 0 && high > 0) return true;
		  if (high - low < 2) return low <= 0 && high >= 0;
		  value = low >= 0 ? low + 1 : high - 1;
		  return true;
	    }
      };
      struct data_s {
	    vvp_fun_tchk_delay*stream;
	    range edge[2]; // rising, falling
      };
      struct control_s {
	    vvp_fun_tchk_delay*stream;
	    range offset;
      };
      struct clock_s {
	    vvp_fun_tchk_delay*stream = nullptr;
	    std::vector<vvp_fun_tchk_setuphold*> setuphold;
	    std::vector<vvp_fun_tchk_recrem*> recrem;
	    std::map<vpiHandle,data_s> data;
	    std::map<vpiHandle,control_s> control;
	    offset_t delay = 0;
      };
      static bool usable_(const vvp_fun_tchk_delay*stream, offset_t rise, offset_t fall);
      static void set_(vvp_fun_tchk_delay*stream, offset_t rise, offset_t fall);
      template <class T> static void restart_(T*fun, vvp_time64_t reference, vvp_time64_t data);

      std::map<vpiHandle,clock_s> clocks_;
};

const char* tchk_exact_solver::collect(__vpiScope*scope)
{
      std::set<vpiHandle> data_signals, control_signals;
      for (auto*item : scope->intern) {
	    if (auto*obj = dynamic_cast<__vpiTchkSetupHold*>(item)) {
		  auto*fun = obj->exact_function();
		  if (obj->reference_condition_ || obj->data_condition_ || obj->data_bit_ ||
		      obj->stamp_ || obj->enable_ || !obj->stamp_constant_ || !obj->enable_constant_)
			return "a $setuphold check has conditions or a bit select";
		  if (!fun->reference_edge_ || !fun->data_edge_)
			return "a $setuphold check does not name both edges";
		  auto&clock = clocks_[obj->reference_];
		  clock.stream = fun->clock_stream;
		  clock.setuphold.push_back(fun);
		  data_signals.insert(obj->data_);
		  auto&data = clock.data[obj->data_];
		  data.stream = fun->data_transport;
		  data.edge[fun->data_edge_ < 0].limit(fun->requested[0], fun->requested[1]);
	    } else if (auto*rr = dynamic_cast<__vpiTchkRecRem*>(item)) {
		  auto*fun = rr->exact_function();
		  if (rr->reference_condition_ || rr->data_condition_ ||
		      rr->stamp_ || rr->enable_ || !rr->stamp_constant_ || !rr->enable_constant_)
			return "a $recrem check has conditions";
		  if (!fun->reference_edge_ || !fun->data_edge_)
			return "a $recrem check does not name both edges";
		  if (fun->clock_shift_ || fun->control_shift_)
			return "the $recrem check already uses delayed signals";
		  auto&clock = clocks_[rr->data_];
		  if (fun->clock_stream) clock.stream = fun->clock_stream;
		  clock.recrem.push_back(fun);
		  control_signals.insert(rr->reference_);
		  auto&control = clock.control[rr->reference_];
		  control.stream = fun->control_stream;
		    // -RECOVERY < clock - control < REMOVAL
		  control.offset.limit(fun->requested[1], fun->requested[0]);
	    }
      }
	// Each signal must have one role, and belong to one clock.
      std::set<vpiHandle> seen;
      std::set<vvp_net_t*> nodes;
      auto once = [&](vpiHandle handle) {
	    auto*sig = dynamic_cast<__vpiSignal*>(handle);
	    return seen.insert(handle).second && sig && nodes.insert(sig->node).second;
      };
      for (auto&clock : clocks_) {
	    if (!once(clock.first)) return "a signal has more than one role";
	    for (auto&item : clock.second.data)
		  if (!once(item.first)) return "a signal has more than one role";
	    for (auto&item : clock.second.control)
		  if (!once(item.first)) return "a signal has more than one role";
      }
      return clocks_.empty() ? "there are no checks" : nullptr;
}

bool tchk_exact_solver::usable_(const vvp_fun_tchk_delay*stream, offset_t rise, offset_t fall)
{
	// Without a named delayed signal the cell cannot see the delay.
      if (!stream || !stream->has_named_terminal) return rise == 0 && fall == 0;
      return stream->can_set_exact();
}

const char* tchk_exact_solver::solve()
{
      if (schedule_simtime() != 0) return "the simulation has started";
      for (auto&item : clocks_) {
	    auto&clock = item.second;
	    clock.delay = 0;
	    for (auto&data : clock.data)
		  for (auto&window : data.second.edge) {
			if (!window.choose()) return "a window is empty";
			clock.delay = std::max(clock.delay, -window.value);
		  }
	    for (auto&control : clock.control) {
		  if (!control.second.offset.choose()) return "a window is empty";
		  clock.delay = std::max(clock.delay, control.second.offset.value);
	    }

	    if (!usable_(clock.stream, clock.delay, clock.delay))
		  return "the clock cannot be delayed";
	    for (auto&data : clock.data)
		  if (!usable_(data.second.stream, clock.delay + data.second.edge[0].value,
			       clock.delay + data.second.edge[1].value))
			return "the data cannot be delayed";
	    for (auto&control : clock.control) {
		  const offset_t delay = clock.delay - control.second.offset.value;
		  if (!usable_(control.second.stream, delay, delay))
			return "the control cannot be delayed";
	    }
      }
      return nullptr;
}

void tchk_exact_solver::set_(vvp_fun_tchk_delay*stream, offset_t rise, offset_t fall)
{
      if (!stream) return;
      tchk_exact_delays delays;
      delays.rise = rise;
      delays.fall = fall;
      stream->set_exact(delays);
}

// Give the edges at the start of the simulation their delays as well.
template <class T> void tchk_exact_solver::restart_(T*fun, vvp_time64_t reference,
						    vvp_time64_t data)
{
      if (fun->have_reference_) schedule_exact_edge(fun, true, reference);
      if (fun->have_data_) schedule_exact_edge(fun, false, data);
      fun->have_reference_ = false;
      fun->have_data_ = false;
}

void tchk_exact_solver::apply()
{
      for (auto&item : clocks_) {
	    auto&clock = item.second;
	    set_(clock.stream, clock.delay, clock.delay);
	    for (auto&data : clock.data)
		  set_(data.second.stream, clock.delay + data.second.edge[0].value,
		       clock.delay + data.second.edge[1].value);
	    for (auto&control : clock.control)
		  set_(control.second.stream, clock.delay - control.second.offset.value,
		       clock.delay - control.second.offset.value);

	    for (auto*fun : clock.setuphold) {
		  fun->exact = true;
		  fun->exact_clock_ = clock.delay;
		  fun->exact_data_ = clock.delay +
			clock.data[fun->vpi_tchk->data_].edge[fun->data_edge_ < 0].value;
		  fun->setup_limit_ = fun->requested[0].ticks;
		  fun->negative_setup = fun->requested[0].negative;
		  fun->hold_limit_ = fun->requested[1].ticks;
		  fun->negative_hold = fun->requested[1].negative;
		  restart_(fun, fun->exact_clock_, fun->exact_data_);
	    }
	    for (auto*fun : clock.recrem) {
		  fun->exact = true;
		  fun->exact_clock_ = clock.delay;
		  fun->exact_control_ = clock.delay -
			clock.control[fun->vpi_tchk->reference_].offset.value;
		  fun->recovery_limit_ = fun->requested[0].ticks;
		  fun->negative_recovery = fun->requested[0].negative;
		  fun->removal_limit_ = fun->requested[1].ticks;
		  fun->negative_removal = fun->requested[1].negative;
		  restart_(fun, fun->exact_control_, fun->exact_clock_);
	    }
      }
}

const char* tchk_apply_exact(__vpiScope*scope)
{
      tchk_exact_solver solver;
      if (const char*error = solver.collect(scope)) return error;
      if (const char*error = solver.solve()) return error;
      solver.apply();
      return nullptr;
}
