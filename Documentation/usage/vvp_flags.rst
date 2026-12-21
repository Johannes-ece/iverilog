VVP Command Line Flags
======================

The vvp command is the simulation run-time engine. The command line for vvp
execution is first the options and flags, then the vvp input file, and finally
extended arguments. Typical usage looks like this::

  % vvp <flags> foo.vvp <extended arguments>

Options/Flags
-------------

These options/flags go before the path to the vvp-executable program. They
effect behavior of the vvp runtime engine, including preparation for
simulation.

* -i

  This flag causes all output to <stdout> to be unbuffered.

* -l<logfile>

  This flag specifies a logfile where all MCI <stdlog> output goes. Specify
  logfile as '-' to send log output to <stderr>. $display and friends send
  their output both to <stdout> and <stdlog>.

* -M<path>

  Add the directory path to the (VPI) module search path. Multiple "-M" flags
  are allowed, and the directories are added in the order that they are given
  on the command line.

  The string "-M-" is special, in that it doesn't add a directory to the
  path. It instead *removes* the compiled directory. This is generally used
  only for development of the vvp engine.

* -m<module>

  Name a VPI module that should be loaded. The vvp engine looks for the named
  module in the module search path, which includes the compiled in default
  directory and directories given by "-M" flags.

  NOTE: Starting with v11.0, the VPI modules to be loaded can be specified
  when you compile your design. This allows the compiler to automatically
  determine the return types of user-defined system functions. If specified at
  compile-time, there is no need to specify them again here.

* -n

  This flag makes $stop or a <Control\-C> a synonym for $finish. It can be
  used to give the program a more meaningful interface when running in a
  non-interactive environment.

* -N

  This flag does the same thing as "-n", but results in an exit code of 1
  if the stimulation calls $stop.  It can be used to indicate a simulation
  failure when running a testbench.

* -q

  Enable quiet mode. This suppresses all output to <stdout> sent via MCD
  bit 0 (e.g. all output from $display and friends). It does not affect
  output to the log file, nor does it affect output to <stdout> sent via
  the STDOUT file descriptor.

* -s

  $stop right away, in the beginning of the simulation. This kicks the
  vvp program into interactive debug mode.

* -v

  Show verbose progress while setting up or cleaning up the runtime
  engine. This also displays some performance information.

* -V

  Print the version of the runtime, and exit.

Extended Arguments
------------------

The extended arguments are available to the simulation runtime, especially
system tasks, system functions and any VPI/PLI code. Extended arguments that
start with a "+" character are left for use by the user via the $plus$flag and
$plus$value functions.

NOTE: The extended arguments must appear *after* the input file name on the
command line.

VCD/FST/LXT Arguments
^^^^^^^^^^^^^^^^^^^^^

If not otherwise specified, the vvp engine will by default use VCD formats to
support the $dumpvars system task. The flags described here can alter that
behavior.

* -none/-vcd-none/-vcd-off/-fst-none

  Disable trace output. The trace output will be stubbed so that no trace file
  is created and the cost of dumping is avoided. All off these options are
  synonyms for turning of dumping.

* -fst

  Generate FST format outputs instead of VCD format waveform dumps. This is
  the preferred output format if using GTKWave or Surfer for viewing waveforms.

* -lxt/-lxt2

  Generate LXT or LXT2format instead of VCD format waveform dumps. The LXT2
  format is more advanced.

* -dumpfile=<name>

  Set the default dumpfile. If unspecified, the default is "dump". This
  command line flag allows you do change it. If no suffix is specified,
  then the suffix will be chosen based on the dump type. In any case, the
  $dumpfile system task overrides this flag.

SDF Support
^^^^^^^^^^^

The Icarus Verilog support for SDF back-annotation can take some extended
arguments to control aspects of SDF support.

* -sdf-warn

  Print warnings during load of/annotation from an SDF file.

* -sdf-info

  Print interesting information about an SDF file while parsing it.

* -sdf-verbose

  Print warnings and info messages.

* -sdf-exact

  Use the exact signed limits of ``$setuphold`` and ``$recrem`` checks.

  Normally all users of a data signal share one delayed copy, and a negative
  limit that does not fit is replaced by zero, which can report violations
  where there are none. Latches often have such limits, since their windows
  for rising and falling data do not overlap. With this option each cell gets
  its own delay for the clock, for each asynchronous control, and for rising
  and for falling data, such that every window contains the clock edge. The
  checks then compare the times at the pins with the limits as they are in the
  SDF file, and the cell stores the value that follows from them. Each delay is
  the smallest that fits. For data that changes inside the window this decides
  which value the cell stores, unless the model makes it ``x`` on a violation.

  This needs an annotation at time 0, checks without conditions, stamp or
  enable events, and data bit selects, an edge for each event, and a window
  that contains a time step for each check with a negative limit. The model has
  to use the delayed signals that the checks declare. A cell for which this is
  not possible is annotated as without the option; ``-sdf-warn`` lists the
  limits that differ from those in the file.

  The delays are inside the cell. An output that depends on a delayed signal
  cannot change before that signal, even if the path delay is shorter. Whether
  a message says setup or hold (or recovery or removal) for a negative limit
  depends on these delays; the line below it has the times at the pins.

Pulse Limits
^^^^^^^^^^^^

A pulse on the input of a module path does not come out if it is shorter than
the reject limit of the path. If it is not, but is shorter than the error limit,
the output is ``x`` for the length of the pulse. By default both limits are the
delay of the path, so all pulses shorter than the delay disappear.

These arguments set the limits for paths compiled with ``-gspecify``. They are
percentages of the path delay, from 0 to 100. A limit that is not given is 100,
and an error limit below the reject limit is raised to it.

* +pulse_r/<percent>

  Set the reject limit of module paths.

* +pulse_e/<percent>

  Set the error limit of module paths.

* +pulse_int_r/<percent>, +pulse_int_e/<percent>

  Set the limits of SDF INTERCONNECT delays.

For example, ``+pulse_r/0 +pulse_e/100`` shows every pulse that is too short
as ``x``, to find glitches that the default hides.

A pulse exactly as long as the reject limit is ``x``, and one exactly as long as
the error limit passes.

The limits of single paths are taken from ``PATHPULSE$`` specparams, and from
PATHPULSE and PATHPULSEPERCENT entries in an SDF file. They always apply; other
simulators may need an option to use the specparams. SDF limits replace those
of specparams, and both replace the percentages above. INTERCONNECT delays only
use the percentages. No limit is ever larger than the delay. Limits are not supported for paths to vector outputs. The
``pulsestyle_ondetect`` and ``showcancelled`` declarations are ignored.

Timing Checks
^^^^^^^^^^^^^

The timing checks of specify blocks (``$setup``, ``$hold``, ``$width`` and so
on) are active when the design was compiled with ``-gspecify``. These arguments
turn them off for one run without compiling again.

* -notimingchecks

  Do not evaluate timing checks. No violation is reported and no notifier
  toggles. Signals that a timing check delays (the delayed reference and
  delayed data of ``$setuphold`` and ``$recrem``) keep their delays, and path
  delays are not affected, so the design behaves as it does when no check
  fails.

* +notimingchecks

  Turn all timing checks off, like -notimingchecks.

* +notimingchecks=<pattern>

  Turn the timing checks off in the instances with a matching hierarchical
  name, and in everything below them. A ``*`` matches any characters,
  including the dots between names. The argument can be given many times.
  This is meant for the first flip-flop of a synchronizer, where a violation
  is expected and should not spread ``x``, while the other checks stay on.
  For example, ``+notimingchecks=*.u_sync*.ff1``. A pattern that matches no
  instance with a timing check gives a warning.

Environment Variables
---------------------

The vvp program pays attention to certain environment variables.

* IVERILOG_DUMPER
