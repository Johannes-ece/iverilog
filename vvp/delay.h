#ifndef IVL_delay_H
#define IVL_delay_H
/*
 * Copyright 2005-2026 Stephen Williams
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

# include  <stddef.h>
# include  "vvp_net.h"
# include  "schedule.h"

enum delay_edge_t {
      DELAY_EDGE_01 = 0, DELAY_EDGE_10, DELAY_EDGE_0z,
      DELAY_EDGE_z1,     DELAY_EDGE_1z, DELAY_EDGE_z0,
      DELAY_EDGE_0x,     DELAY_EDGE_x1, DELAY_EDGE_1x,
      DELAY_EDGE_x0,     DELAY_EDGE_xz, DELAY_EDGE_zx,
      DELAY_EDGE_COUNT
};

/*
 * Instances of this object are functions that calculate the delay for
 * the transition from the source vvp_bit4_t value to the destination
 * value.
 */
class vvp_delay_t {

    public:
      vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall);
      vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall, vvp_time64_t decay);
      ~vvp_delay_t();

      vvp_time64_t get_delay(vvp_bit4_t from, vvp_bit4_t to);
      vvp_time64_t get_min_delay() const;

      void set_rise(vvp_time64_t val);
      void set_fall(vvp_time64_t val);
      void set_decay(vvp_time64_t val);
      void set_ignore_decay();

    private:
      vvp_time64_t rise_, fall_, decay_;
      vvp_time64_t min_delay_;
      bool ignore_decay_;

      void calculate_min_delay_();
};

/* vvp_fun_delay
 * This is a lighter weight version of vvp_fun_drive, that only
 * carries delays. The output that it propagates is vvp_vector4_t so
 * drive strengths are lost, but then again it doesn't go through the
 * effort of calculating strength values either.
 *
 * The node needs a pointer to the vvp_net_t input so that it knows
 * how to find its output when propagating delayed output.
 *
 * NOTE: This node supports vec4 and real by repeating whatever was
 * input. This is a bit of a hack, as it may be more efficient to
 * create the right type of vvp_fun_delay_real.
 */
class vvp_fun_delay  : public vvp_net_fun_t, private vvp_gen_event_s {

      enum delay_type_t {UNKNOWN_DELAY, VEC4_DELAY, VEC8_DELAY, REAL_DELAY};
      struct event_ {
	    explicit event_(vvp_time64_t s) : sim_time(s) {
		  ptr_real = 0.0;
		  next = NULL;
	    }
	    void (vvp_fun_delay::*run_run_ptr)(const struct vvp_fun_delay::event_*cur);
	    const vvp_time64_t sim_time;
	    vvp_vector4_t ptr_vec4;
	    vvp_vector8_t ptr_vec8;
	    double ptr_real;
	    struct event_*next;
      };

    public:
      vvp_fun_delay(vvp_net_t*net, unsigned width, const vvp_delay_t&d);
      ~vvp_fun_delay() override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void recv_vec8(vvp_net_ptr_t port, const vvp_vector8_t&bit) override;
      void recv_real(vvp_net_ptr_t port, double bit,
                     vvp_context_t) override;

      void recv_vec4_pv(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t ctx) override;
      void recv_vec8_pv(vvp_net_ptr_t ptr, const vvp_vector8_t&bit,
			unsigned base, unsigned vwid) override;

    private:
      virtual void run_run() override;


      void run_run_vec4_(const struct vvp_fun_delay::event_*cur);
      void run_run_vec8_(const struct vvp_fun_delay::event_*cur);
      void run_run_real_(const struct vvp_fun_delay::event_*cur);

    private:
      vvp_net_t*net_;
      vvp_delay_t delay_;
      delay_type_t type_;
      bool initial_; // Indicates if the value is still the initial value.

      vvp_vector4_t cur_vec4_;
      vvp_vector8_t cur_vec8_;
      double cur_real_;
      vvp_time64_t round_, scale_; // Needed to scale variable time values.

      struct event_ *list_;
      void enqueue_(struct event_*cur)
      {
	    if (list_) {
		  cur->next = list_->next;
		  list_->next = cur;
		  list_ = cur;
	    } else {
		  cur->next = cur;
		  list_ = cur;
	    }
      }
      struct event_* dequeue_(void)
      {
	    if (list_ == 0)
		  return 0;
	    struct event_*cur = list_->next;
	    if (list_ == cur)
		  list_ = 0;
	    else
		  list_->next = cur->next;
	    return cur;
      }
      bool clean_pulse_events_(vvp_time64_t use_delay, const vvp_vector4_t&bit);
      bool clean_pulse_events_(vvp_time64_t use_delay, const vvp_vector8_t&bit);
      bool clean_pulse_events_(vvp_time64_t use_delay, double bit);
// Delete this when done!
      void clean_pulse_events_(vvp_time64_t use_delay);
};

/*
* These objects implement module delay paths. The fun_modpath functor
* is the output of the modpath, and the vvp_fun_modpath_src is the
* source of the modpath. The modpath source tracks events on the
* inputs to enable delays, and the vvp_fun_modpath, when it's time to
* schedule, looks at the associated modpath_src objects for which
* paths are active.
*/
class vvp_fun_modpath;
class vvp_fun_modpath_src;
class modpath_delay_term;

/*
 * The pulse limits of a delay. A pulse shorter than the reject limit does
 * not come out. One that is not, but is shorter than the error limit, comes
 * out as x. The limits are times, or percentages of the delay, and are
 * never larger than the delay. By default both are the delay itself.
 */
struct vvp_pulse_limits_s {
      vvp_pulse_limits_s() : kind(DEFAULT), reject(0), error(0) { }

      void set_times(vvp_time64_t r, vvp_time64_t e)
      { kind = TIMES; reject = r; error = e < r ? r : e; }
      void set_percent(double r, double e);

	// The limits for a given delay. Return false if both are the delay.
      bool apply(vvp_time64_t delay, vvp_time64_t&r, vvp_time64_t&e) const;

	// The limits from +pulse_r/N and +pulse_e/N, or for INTERCONNECT
	// delays from +pulse_int_r/N and +pulse_int_e/N.
      static const vvp_pulse_limits_s& global(bool interconnect);

      enum { DEFAULT, TIMES, PERCENT } kind;
      vvp_time64_t reject, error; // Percentages are in 1/1000 percent.
};
class vvp_path_cond;
struct modpath_scalar_event;
struct modpath_scalar_state;
struct __vpiModPath;
struct __vpiModPathTerm;

class vvp_fun_modpath  : public vvp_net_fun_t, private vvp_gen_event_s {

    public:
      vvp_fun_modpath(vvp_net_t*net, unsigned width, __vpiModPath*path);
      ~vvp_fun_modpath() override;

      void add_modpath_src(vvp_fun_modpath_src*that, bool ifnone,
                           const __vpiModPathTerm*input);

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;

      vpiHandle iterate_driver();

	// Tell the user if these limits cannot be used here.
      void check_pulse_limits(const vvp_pulse_limits_s&limits) const;

    private:
      virtual void run_run() override;
      void scalar_request_(vvp_bit4_t value, vvp_time64_t delay,
                           vvp_time64_t reject_limit, vvp_time64_t error_limit);
      friend struct modpath_scalar_event;
      friend class modpath_delay_term;

    private:
      vvp_net_t*net_;

      vvp_vector4_t cur_vec4_;
      modpath_scalar_state*scalar_;

      vvp_fun_modpath_src*src_list_;
      vvp_fun_modpath_src*ifnone_list_;

    private: // not implemented
      vvp_fun_modpath(const vvp_fun_modpath&);
      vvp_fun_modpath& operator= (const vvp_fun_modpath&);
};

class vvp_fun_modpath_src  : public vvp_net_fun_t {

      friend class vvp_fun_modpath;

    public:
      explicit vvp_fun_modpath_src(vvp_time64_t const del[12], bool wait_for_edge = false);
    protected:
      ~vvp_fun_modpath_src() override;

    public:
      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      virtual bool test_vec4(const vvp_vector4_t&bit);

	// Edges for the source may only have been noted so far.
      void quiet_flush() const
      { if (source_->quiet_) source_->quiet_->quiet_end(); }

      void get_delay12(vvp_time64_t out[12]) const;
      void put_delay12(const vvp_time64_t in[12]);

      void set_condition(const vvp_path_cond*cond) { condition_ = cond; }

	// Paths with the same source and edge all start at the same time, so
	// only the first of them is connected to the source.
      void set_source(const vvp_fun_modpath_src*first) { source_ = first; }

      void set_pulse_limits(const vvp_pulse_limits_s&limits) { pulse_ = limits; }
      void pulse_limits(vvp_time64_t delay, vvp_time64_t&reject, vvp_time64_t&error) const
      {
	    if (!pulse_.apply(delay, reject, error))
		  vvp_pulse_limits_s::global(false).apply(delay, reject, error);
      }

    private:
	// Look at the condition of the path.
      bool enabled_() const;

      vvp_time64_t wake_time() const { return source_->wake_time_; }
      bool waiting_for_edge() const { return source_->waiting_for_edge_; }

	// Used by vvp_fun_modpath to keep a list of modpath_src objects.
      vvp_fun_modpath_src*next_;
      const __vpiModPathTerm*input_;

      const vvp_fun_modpath_src*source_;
      vvp_time64_t wake_time_;
	// The condition is evaluated here, or it is a net that sets the flag.
      const vvp_path_cond*condition_;
      bool condition_flag_;
      bool waiting_for_edge_;
	// The net that has edges for this source, or nil.
      vvp_net_t*quiet_ = 0;
    protected:
      void quiet_wake_(vvp_time64_t time)
      {
	    if (waiting_for_edge_ || time > wake_time_) wake_time_ = time;
	    waiting_for_edge_ = false;
      }
      void quiet_set_(vvp_net_t*net) { quiet_ = net; }
      bool quiet_is_set_() const { return quiet_ != 0; }
    private:
	// Keep the state that changes with every input event together,
	// ahead of the delays.
      vvp_time64_t delay_[12];
      vvp_pulse_limits_s pulse_;

    private:
      vvp_fun_modpath_src(const vvp_fun_modpath_src&);
      vvp_fun_modpath_src& operator = (const vvp_fun_modpath_src&);
};

class vvp_fun_modpath_edge  : public vvp_fun_modpath_src {

    public:
      vvp_fun_modpath_edge(vvp_time64_t del[12], bool pos, bool neg);

      bool test_vec4(const vvp_vector4_t&bit) override;
      bool quiet_check(vvp_net_ptr_t port, vvp_quiet_clock_s&quiet) override;
      void quiet_begin(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;
      void quiet_end(vvp_net_ptr_t port, const vvp_quiet_clock_s&quiet) override;

    private:
      vvp_bit4_t old_value_;
      bool posedge_;
      bool negedge_;
};

/*
* The intermodpath is used to implement the SDF INTERCONNECT feature
* Upon a (INTERCONNECT ...) statement an intermodpath will be inserted
* between port1 and port2 and its delay can be annotated
*/
struct intermodpath_word_events;

class vvp_fun_intermodpath;

// A pending edge of a scalar INTERCONNECT delay.
struct intermodpath_scalar_event : public event_s {
      intermodpath_scalar_event() = default;
      ~intermodpath_scalar_event() override;
      void run_run() override;
      void dispose() override;
      void single_step_display() override;
      void detach();

      vvp_fun_intermodpath*owner = nullptr;
      vvp_time64_t due = 0;
      intermodpath_scalar_event*next_bit = nullptr;
      // Links for the owner's pending list.
      intermodpath_scalar_event*link_prev = nullptr;
      intermodpath_scalar_event*link_next = nullptr;
      vvp_scalar_t target;
      // The event is in the scheduler's queue, or is being run.
      bool busy = false;
      // This is the event that is part of its functor.
      bool embedded = false;

      static void* operator new(size_t size);
      static void operator delete(void*ptr);
};

class vvp_fun_intermodpath  : public vvp_net_fun_t, private vvp_gen_event_s {

    public:
      vvp_fun_intermodpath(vvp_net_t*net, unsigned width);
      vvp_fun_intermodpath(vvp_net_t*net, vvp_scalar_t initial);
      ~vvp_fun_intermodpath() override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;

	// The value that a scalar path now sends, if it is a scalar path.
      bool output_scalar(vvp_scalar_t&value) const;
	// The receiver of this path was a net that passes on only changes
	// and is now left out.
      void set_filtered(bool flag) { filtered_ = flag; }

      void get_delay12(vvp_time64_t out[12]) const;
      void get_delay12(double out[12]) const;
      virtual void put_delay12(const vvp_time64_t in[12], const double real[12]);

    protected:
      bool receive_scalar(vvp_scalar_t drive, const vvp_fun_intermodpath&timing,
                          intermodpath_word_events*word = nullptr);
      void follow_undelayed(vvp_scalar_t drive);
      virtual void deliver_scalar(vvp_scalar_t drive, bool publish);

    private:
      void run_run() override;
      intermodpath_scalar_event* new_event_(vvp_scalar_t drive, vvp_time64_t due);
      void pending_push_(intermodpath_scalar_event*item);
      void pending_erase_(intermodpath_scalar_event*item);
      friend struct intermodpath_scalar_event;

    private:
	// What every input change and every delivery use is first, to take
	// as few cache lines as possible.
      vvp_net_t*net_;

	// A scalar connection keeps the requested value, the value that was
	// delivered and the edges that are still pending. Wider connections
	// use cur_vec4_ only.
      bool scalar_;
      bool width_known_;
      bool filtered_ = false;
      vvp_bit4_t bit_;
      vvp_scalar_t delivered_;
      intermodpath_scalar_event*pending_head_ = nullptr;
      intermodpath_scalar_event*pending_tail_ = nullptr;

      vvp_time64_t delay_[12] = {};
	// Most of the time there is only one edge pending, so this one needs
	// no allocation.
      intermodpath_scalar_event event_;

      vvp_vector4_t cur_vec4_;
      // Retain annotation values independently of the effective event delays.
      double delay_real_[12] = {};

    private: // not implemented
      vvp_fun_intermodpath(const vvp_fun_intermodpath&);
      vvp_fun_intermodpath& operator= (const vvp_fun_intermodpath&);
};

#endif /* IVL_delay_H */
