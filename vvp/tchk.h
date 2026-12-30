#ifndef IVL_tchk_H
#define IVL_tchk_H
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

# include "vvp_net.h"
# include <memory>
# include <vector>

class __vpiScope;
class __vpiHandle;
struct __vpiSignal;
class __vpiTchkWidth;
class __vpiTchkPeriod;
class __vpiTchkTwoEvent;
class __vpiTchkRecRem;
class __vpiTchkSetupHold;

// Keep the sign with its quantized magnitude when committing both limits.
struct tchk_limit {
      vvp_time64_t ticks;
      bool negative;
};

// The record values use the declaring module's units. Reject values that
// cannot be rounded to its precision and represented in simulator ticks.
bool vpip_tchk_delay_to_ticks(double value, const __vpiScope* scope,
                               vvp_time64_t& ticks);

// Keep the raw input on port 0 so removing a startup shift restores the
// original fanout order. A shifted pulse arrives at port 1.
class vvp_fun_tchk_pulse : public vvp_net_fun_t {
    public:
      bool use_delayed_input = false;
    protected:
      bool accepts_input(vvp_net_ptr_t port) const
      { return port.port() == (use_delayed_input ? 1U : 0U); }
};

class vvp_fun_tchk_width : public vvp_fun_tchk_pulse {
    public:
      vvp_fun_tchk_width(int start_edge, vvp_time64_t limit,
                         vvp_time64_t threshold, unsigned condition_code);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t) override;
      bool quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet) override;
      void quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      void quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;

      static void* operator new(std::size_t size) { return heap_.alloc_line(size); }

    private:
	// All that an event needs fits in one cache line, this check sees
	// every clock edge.
      enum { UNKNOWN, SIMPLE, CONDITIONAL, OFF } mode_ : 8;
      bool have_opening_;
      signed char start_edge_;
      signed char close_edge_;
      vvp_bit4_t previous_;
      unsigned condition_code_;
      vvp_time64_t limit_;
      vvp_time64_t threshold_;
      vvp_time64_t opening_time_;
    public:
      __vpiTchkWidth* vpi_tchk;
    private:
      void violation(vvp_time64_t now, vvp_time64_t width);
      friend class __vpiTchkWidth;
};

class vvp_fun_tchk_period : public vvp_fun_tchk_pulse {
    public:
      vvp_fun_tchk_period(int reference_edge, vvp_time64_t limit,
                          unsigned condition_code);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t) override;
      __vpiTchkPeriod* vpi_tchk;

    private:
      vvp_bit4_t previous_;
      unsigned condition_code_;
      int reference_edge_;
      vvp_time64_t limit_;
      vvp_time64_t reference_time_;
      bool have_reference_;
      void violation(vvp_time64_t now, vvp_time64_t period);
      friend class __vpiTchkPeriod;
};

/* Standalone SETUP/HOLD and RECOVERY/REMOVAL share terminal/limit storage.
 * Each kind selects its timestamp role and lower endpoint explicitly. */
/*
 * The reference and data terminals of a two-signal timing check. The
 * handles do not change once the netlist is compiled, so the checks look
 * up their signal objects once instead of on every delivered value.
 */
struct tchk_signal_pair {
      __vpiSignal*reference = nullptr;
      __vpiSignal*data = nullptr;
      void lookup(__vpiHandle*reference_handle, __vpiHandle*data_handle)
      {
	    if (!reference) lookup_(reference_handle, data_handle);
      }
    private:
      void lookup_(__vpiHandle*reference_handle, __vpiHandle*data_handle);
};

/*
 * A setting that the paired checks derive other values from. The checks
 * keep these values until any setting changes.
 */
extern unsigned tchk_settings_version;

template <class T> class tchk_setting {
    public:
      explicit tchk_setting(T value = T()) : value_(value) { }
      operator const T&() const { return value_; }
      T operator->() const { return value_; }
      T operator= (T value)
      {
	    value_ = value;
	    tchk_settings_version += 1;
	    return value;
      }
      T operator+= (T value) { return *this = value_ + value; }
    private:
      T value_;
};

/*
 * This is the part of $setuphold and $recrem that an event needs if the
 * check has no conditions and its terminals are different nets. These
 * checks see every clock edge of every cell, so it fits in one cache line.
 */
class vvp_fun_tchk_paired : public vvp_net_fun_t {
    public:
      vvp_fun_tchk_paired(int reference_edge, int data_edge);

      static void* operator new(std::size_t size) { return heap_.alloc_line(size); }

    protected:
	// Note the new value. Is this an event of the check?
      bool simple_event_(unsigned role, vvp_bit4_t next)
      {
	    const vvp_bit4_t before = previous_[role];
	    if (before == next) return false;
	    previous_[role] = next;
	    const int want = role ? data_edge_ : reference_edge_;
	    return want == 0 || edge(before, next) == want;
      }

      unsigned made_for_;      // tchk_settings_version, or 0
      bool simple_;            // Nothing but the fields here is needed.
      bool listens_[4];        // The ports that deliver a terminal
      bool include_zero_;
      signed char reference_edge_, data_edge_;
      bool have_reference_, have_data_;
      vvp_bit4_t previous_[2];
      vvp_time64_t reference_time_, data_time_;
      vvp_time64_t before_, after_; // The window around the reference

      bool quiet_check_(unsigned port, unsigned role, vvp_quiet_clock_s&quiet) const;
      void quiet_end_(unsigned port, unsigned role, const vvp_quiet_clock_s&quiet);
};

class vvp_fun_tchk_two_event : public vvp_net_fun_t {
    public:
      vvp_fun_tchk_two_event(int kind, int reference_edge, int data_edge,
                             vvp_time64_t limit, unsigned reference_condition_value,
                             unsigned data_condition_value);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t) override;
      __vpiTchkTwoEvent* vpi_tchk;

      unsigned data_bit_plus_one = 0;
    private:
      int kind_;
      const char* name() const;
      vvp_bit4_t previous_[2];
      unsigned condition_values_[2];
      int reference_edge_;
      int data_edge_;
      vvp_time64_t limit_;
      vvp_time64_t timestamp_;
      bool have_timestamp_;
      tchk_signal_pair signals_;
      void process_events(bool reference_event, bool data_event);
      void violation(vvp_time64_t now, vvp_time64_t interval);
      friend class __vpiTchkTwoEvent;
};

class vvp_fun_tchk_setuphold;
class vvp_fun_tchk_delay;

// The timing nodes and named transports owned by one cell. The two
// SETUPHOLDs use opposite data edges and share the RECREM clock.
struct vvp_recrem_group {
      vvp_net_t *rr, *clock, *control, *sh[2];
      vvp_time64_t initial_data_x_due;
      std::vector<vvp_net_t*> clock_pulses, control_pulses;
      // Only falling-clock groups rewire control WIDTH on its original port.
      vvp_net_t*raw_control;
};

/*
 * Exact signed limits.
 *
 * With the usual scheme all users of a data signal share one delayed copy,
 * and some combinations of negative limits cannot be met. In particular, the
 * windows for rising and falling data of a latch often need different data
 * delays. The exact scheme finds a delay for the clock, for each asynchronous
 * control, and for rising and for falling data, so that in the delayed time
 * every window contains the clock edge:
 *
 *     -HOLD < data - clock < SETUP,  -RECOVERY < clock - control < REMOVAL
 *
 * That is possible if each window with a negative limit contains a tick. The
 * cell gets the delayed signals and so stores the correct value, and the
 * checks are exact.
 */
struct tchk_exact_delays {
      vvp_time64_t rise = 0, fall = 0;
};

// Solve and apply the requested limits of all the $setuphold and $recrem
// checks in the scope. Return nil, or the reason why nothing was changed.
extern const char* tchk_apply_exact(__vpiScope*scope);

/* A combined declaration is one observable timing check, with independent
 * reference/data histories and recovery/removal limits. */
class vvp_fun_tchk_recrem : public vvp_fun_tchk_paired {
    public:
      vvp_fun_tchk_recrem(int reference_edge, int data_edge,
                             vvp_time64_t recovery_limit, vvp_time64_t removal_limit,
                             unsigned reference_condition_value,
                             unsigned data_condition_value);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t) override;
      bool quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet) override;
      void quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      void quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      __vpiTchkRecRem* vpi_tchk;
      tchk_setting<bool> negative_recovery, negative_removal;
      bool joint_shifts(vvp_time64_t&clock, vvp_time64_t&control) const;
      void bind_joint(vvp_time64_t clock, vvp_time64_t control);
      void bind_startup_group(vvp_recrem_group group);
      bool static_signed() const
      { return !startup_group_ && (negative_recovery || negative_removal); }
      const char* configure(tchk_limit recovery, tchk_limit removal, bool signed_request);
      void approximate_signed();

      vvp_fun_tchk_delay*clock_stream = nullptr;
      vvp_fun_tchk_delay*control_stream = nullptr;
      tchk_limit requested[2] = {{0,false},{0,false}};
      tchk_setting<bool> exact;
      void exact_event(bool reference) { process_events(reference, !reference); }

    private:
      friend class tchk_exact_solver;
      tchk_setting<vvp_time64_t> exact_clock_, exact_control_;
      tchk_signal_pair signals_;
      std::unique_ptr<vvp_recrem_group> startup_group_;
      tchk_setting<vvp_time64_t> clock_shift_, control_shift_;
      bool can_change_shifts(vvp_time64_t next_data_shift) const;
      void set_group_shifts(const vvp_recrem_group& group, vvp_time64_t clock,
                            vvp_time64_t control, vvp_time64_t data, bool signed_rr);
      friend class vvp_fun_tchk_delay;
      vvp_time64_t effective_recovery() const;
      vvp_time64_t effective_removal() const;
      void update_simple_();
	// The net that has edges for this check. made_for_ is 0 then.
      vvp_net_t*quiet_ = nullptr;
      unsigned quiet_try_ = 0;
      unsigned condition_values_[2];
      tchk_setting<vvp_time64_t> recovery_limit_, removal_limit_;
      void process_events(bool reference_event, bool data_event);
      void violation(vvp_time64_t now, bool recovery, vvp_time64_t interval);
      friend class __vpiTchkRecRem;
};

// A raw signal has one transport stream per instance, independent of how many
// timing declarations or explicitly named delayed wires receive that stream.
class vvp_fun_tchk_delay : public vvp_net_fun_t {
    public:
      explicit vvp_fun_tchk_delay(vvp_net_t*output);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t context) override;
      bool quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet) override;
      void quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      void quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      const char* configure(const vvp_fun_tchk_setuphold*changed, vvp_time64_t setup,
                     vvp_time64_t hold, bool negative);
      const char* configure_initial();
      const char* configure_reference(vvp_fun_tchk_setuphold*changed,
                     vvp_time64_t setup, vvp_time64_t hold, bool negative);
      // Use separate delays for rising and falling values.
      void set_exact(const tchk_exact_delays&delays);
      bool can_set_exact() const;
      void deliver_exact(struct tchk_exact_value_s*event);

      std::vector<vvp_fun_tchk_setuphold*> checks;
      std::vector<vvp_net_t*> reference_checks;
      tchk_setting<vvp_time64_t> shift;
      bool unsupported_consumer = false;
      bool joint_recrem = false;
      vvp_fun_tchk_recrem* startup_recrem = nullptr;
      bool has_named_terminal = false;
      bool delivered_or_queued() const { return data_delivered_or_queued_; }
    private:
      const char* relative_shift(const vvp_fun_tchk_setuphold* changed,
                    vvp_time64_t setup, vvp_time64_t hold, bool negative,
                    vvp_time64_t& next) const;
      friend class vvp_fun_tchk_recrem;
      vvp_net_t*output_;
      vvp_bit4_t last_raw_ = BIT4_X;
      bool data_delivered_or_queued_ = false;
      bool transport_started_ = false;
      struct exact_state;
      std::unique_ptr<exact_state> exact_;
      void recv_exact_(vvp_bit4_t before, vvp_bit4_t after);
      friend class tchk_exact_solver;

    public:
      ~vvp_fun_tchk_delay() override;
};

class vvp_fun_tchk_setuphold : public vvp_fun_tchk_paired {
    public:
      // All checks on the same clock use the same reference delivery.
      tchk_setting<vvp_time64_t> reference_shift;
      tchk_setting<bool> negative_setup;
      vvp_fun_tchk_delay* annotatable_reference = nullptr;
      bool has_edge_qualifiers() const { return reference_edge_ && data_edge_; }
      bool static_negative_setup() const { return negative_setup && !annotatable_reference; }
      vvp_time64_t negative_setup_magnitude() const
      { return negative_setup ? vvp_time64_t(setup_limit_) : 0; }
      bool accepts_reference_shift(vvp_time64_t shift) const;
      bool joint_data_pair(const vvp_fun_tchk_setuphold& peer, bool falling_clock, bool startup) const;
      void approximate_negative_setup();
      tchk_setting<vvp_fun_tchk_delay*> data_transport;
      bool connected = true; // false if +notimingchecks turned it off
      const char* configure(tchk_limit setup, tchk_limit hold);
      tchk_setting<bool> negative_hold;
      vvp_fun_tchk_setuphold(int reference_edge, int data_edge,
                             vvp_time64_t setup_limit, vvp_time64_t hold_limit,
                             unsigned reference_condition_value,
                             unsigned data_condition_value);
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t& value,
                     vvp_context_t) override;
      bool quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet) override;
      void quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      void quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      __vpiTchkSetupHold* vpi_tchk;

      vvp_fun_tchk_delay*clock_stream = nullptr;
      tchk_limit requested[2] = {{0,false},{0,false}};
      tchk_setting<bool> exact;
      void exact_event(bool reference) { process_events(reference, !reference); }

    private:
      friend class tchk_exact_solver;
      tchk_setting<vvp_time64_t> exact_clock_, exact_data_;
      vvp_time64_t clock_delay_() const { return exact ? exact_clock_ : reference_shift; }
      vvp_time64_t data_delay_() const { return exact ? exact_data_ : data_transport->shift; }
      void effective_window_(vvp_time64_t&setup, vvp_time64_t&hold) const;
      void update_simple_();
	// The net that has edges for this check. made_for_ is 0 then.
      vvp_net_t*quiet_ = nullptr;
      unsigned quiet_try_ = 0;
      unsigned condition_values_[2];
      tchk_setting<vvp_time64_t> setup_limit_, hold_limit_;
      bool reference_annotation_open() const;
      void process_events(bool reference_event, bool data_event);
      void violation(vvp_time64_t now, bool setup, vvp_time64_t interval,
                     vvp_time64_t limit);
      tchk_signal_pair signals_;
      friend class __vpiTchkSetupHold;
      bool approximate_qualified_hold();
      friend class vvp_fun_tchk_delay;
};

#endif
