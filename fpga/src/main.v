module main
(
    input clk_50M, rstn,
    input trigger,
    output sa_signal,
    output [7:0] data_idx
);
    wire clk_400M, clk_100M, clk_200M;
    pll pll_inst(
        .inclk0(clk_50M),
        .c0(clk_400M),
        .c1(clk_100M),
        .c2(clk_200M)
    );

    wire clk_1M;
    DIV #(400) div(
        .clk(clk_400M),
        .rstn(rstn),
        .clk_div(clk_1M)
    );

    wire first_signal;
    EquivalentTrigger #(
        .CLK_FREQ(400_000_000),
        .DELTA_T(5)
    ) et1(
        .clk(clk_400M),
        .rstn(rstn),
        .trigger(trigger),
        .eq_signal(sa_signal),
        .first_signal(first_signal)
    );

    reg [7:0] r_data_idx;
    always @(negedge sa_signal or negedge rstn)
    begin
        if (!rstn)
        begin
            r_data_idx <= 8'd0;
        end
        else
        begin
            if (first_signal)
            begin
                r_data_idx <= 8'd0;
            end
            else
            begin
                r_data_idx <= r_data_idx == 8'd199 ? 8'd0 : r_data_idx + 8'd1;
            end
        end
    end

    assign data_idx = r_data_idx;
endmodule

module EquivalentTrigger
#(
    parameter CLK_FREQ = 400_000_000,
    parameter DELTA_T = 5  // ns
)
(
    input clk, rstn,
    input trigger,
    output eq_signal, first_signal
);
    localparam CLK_T = 1_000_000_000 / (CLK_FREQ / 1_000) ;  // ps
    localparam EQ_TRIGGER_CNT = 5 * 1000 / CLK_T;
    localparam DELTA_CNT = DELTA_T * 1000 / CLK_T;
    localparam PERIOD_CNT = 200;
    
    wire trigger_signal = trigger;
    // SignalSync ss(
    //     .clk(clk),
    //     .rstn(rstn),
    //     .signal(trigger),
    //     .signal_sync(trigger_signal)
    // );  // 延迟2
    // always @(posedge clk or negedge rstn)
    // begin
    //     if (!rstn)
    //     begin
    //         trigger_signal <= 1'b0;
    //     end
    //     else
    //     begin
    //         trigger_signal <= trigger;
    //     end
    // end

    // wire trigger_posedge;
    // PosedgeDetector pdt(
    //     .clk(clk),
    //     .rstn(rstn),
    //     .signal_sync(trigger_signal),
    //     .signal_posedge(trigger_posedge)
    // );  // 延迟1
    
    localparam IDLE = 2'd0, DELAY = 2'd1, TRIG = 2'd2, ADD = 2'd3;
    reg [1:0] stn;
    wire [1:0] stc;
    FSM #(
        .N(4),
        .INITIAL_STATE(IDLE)
    ) fsm(
        .clk(clk),
        .rstn(rstn),
        .stn(stn),
        .stc(stc)
    );

    localparam PCW = $clog2(PERIOD_CNT + 1);
    reg [PCW-1:0] period_idx;

	wire delay_done, trig_done;
    reg [31:0] delay_load;
    Timer #(32) delay_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(stc == DELAY),
        .load((period_idx == 0) ? 0 : period_idx * DELTA_CNT - 2),
        .done(delay_done)
    );

    Timer #($clog2(EQ_TRIGGER_CNT)) trig_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(stc == TRIG),
        .load(EQ_TRIGGER_CNT - 1),
        .done(trig_done)
    );

    always @(*)
    begin
        case (stc)
            IDLE: stn = trigger_signal ? (period_idx == PERIOD_CNT ? ADD : DELAY) : IDLE;
            DELAY: stn = delay_done ? TRIG : DELAY;
            TRIG: stn = trig_done ? ADD : TRIG;
            ADD: stn = ~trigger_signal ? IDLE : ADD;
            default: stn = IDLE;
        endcase
    end

    always @(posedge clk or negedge rstn)
    begin
        if (!rstn)
        begin
            period_idx <= 0;
        end
        else
        begin
            case (stc)
                IDLE:
                begin
                    period_idx <= period_idx;
                end

                DELAY:
                begin
                    period_idx <= period_idx;
                end

                TRIG:
                begin
                    period_idx <= period_idx;
                end

                ADD:
                begin
                    period_idx <= (stn == IDLE ? (period_idx == PERIOD_CNT ? 0 : period_idx + 1) : period_idx);
                end

                default: 
                begin
                    period_idx <= period_idx;
                end
            endcase
        end
    end

    assign eq_signal = period_idx == 0 ? (trigger && (stc != ADD && stc != TRIG)) : (stc == TRIG);
    assign first_signal = period_idx == 0 && trigger;
endmodule
