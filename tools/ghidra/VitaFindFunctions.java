// Headless pre-script for a second analysis pass over a Vita ELF: functions only reached through
// pointers (vtables, callback tables) - every odd (Thumb) word in the loaded segments that points
// into the code where no function is yet and lands on a prologue (push / stmdb sp! / sub sp) - and
// Ghidra's ARM Aggressive Instruction Finder on for the rest.
// Usage: ghidra-analyzeHeadless ... -process <program> -preScript VitaFindFunctions.java
//@category ChaosRings

import java.math.BigInteger;
import java.util.TreeSet;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSetView;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.mem.Memory;
import ghidra.program.model.mem.MemoryBlock;

public class VitaFindFunctions extends GhidraScript {
    AddressSetView initialized;

    boolean prologue(Address a) throws Exception {
        Memory mem = currentProgram.getMemory();
        // (a target with no bytes - in an uninitialized block, or its last byte past one's end - is no start, and
        // skipped rather than stopping the whole run on getShort's MemoryAccessException)
        if (initialized == null) initialized = mem.getAllInitializedAddressSet();
        if (!initialized.contains(a, a.add(1))) return false;
        int h = mem.getShort(a) & 0xffff;
        return (h & 0xfe00) == 0xb400        // push {..} / push {.., lr}
            || h == 0xe92d                   // push.w / stmdb sp!, {..}
            || (h & 0xff80) == 0xb080;       // sub sp, #n
    }

    @Override
    public void run() throws Exception {
        setAnalysisOption(currentProgram, "ARM Aggressive Instruction Finder", "true");
        Memory mem = currentProgram.getMemory();
        Register tmode = currentProgram.getProgramContext().getRegister("TMode");
        TreeSet<Address> found = new TreeSet<>();
        for (MemoryBlock b : mem.getBlocks()) {
            if (!b.isInitialized()) continue;
            for (Address a = b.getStart(); a.compareTo(b.getEnd().subtract(3)) <= 0; a = a.add(4)) {
                long v = mem.getInt(a) & 0xffffffffL;
                if ((v & 1) == 0) continue;
                Address t = toAddr(v & ~1L);
                MemoryBlock tb = mem.getBlock(t); // (any executable block, not only the last listed)
                if (tb == null || !tb.isExecute() || getFunctionContaining(t) != null) continue;
                // code already there: only an instruction starting at t, in Thumb (one inside another isn't a start)
                Instruction in = getInstructionContaining(t);
                if (in != null && (!in.getAddress().equals(t)
                        || !BigInteger.ONE.equals(currentProgram.getProgramContext().getValue(tmode, t, false))))
                    continue;
                if (prologue(t)) found.add(t);
            }
        }
        int made = 0;
        for (Address t : found) {
            if (getFunctionContaining(t) != null) continue;
            if (getInstructionAt(t) == null) { // (disassembled already: the function alone)
                currentProgram.getProgramContext().setValue(tmode, t, t, BigInteger.ONE);
                if (!disassemble(t)) continue;
            }
            if (createFunction(t, null) != null) ++made;
        }
        println(String.format("VitaFindFunctions: %d pointer targets on a prologue, %d functions made; aggressive finder on",
                              found.size(), made));
    }
}
