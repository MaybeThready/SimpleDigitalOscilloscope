module main
(
    input clk_50M, rstn,
    input trigger_inv,
    input [1:0] mode,  // 0-20ms实时采样，1-2us等效采样，2-100ns等效采样
    output sa_signal,
    output adc_signal,
    output adc_rst_signal,
    output [1:0] mode_led,
    output square_wave
);
    wire clk_100M, clk_200M, clk_400M;
    pll pll_inst(
        .inclk0(clk_50M),
        .c0(),
        .c1(clk_100M),
        .c2(clk_200M)
    );
    assign clk_400M = clk_200M;

    wire first_signal_100ns;
    wire sa_signal_100ns;
    wire trigger_div10;

    wire trigger_raw = ~trigger_inv;
    wire trigger;

    SignalSync ss(
        .clk(clk_400M),
        .rstn(rstn),
        .signal(trigger_raw),
        .signal_sync(trigger)
    );

    DIV #(10) div10(
        .clk(trigger),
        .rstn(rstn),
        .clk_div(trigger_div10)
    );

    wire trigger_div20;
    DIV #(100) div20(
        .clk(trigger),
        .rstn(rstn),
        .clk_div(trigger_div20)
    );

    DIV #(2000) div2000(
        .clk(clk_200M),
        .rstn(rstn),
        .clk_div(square_wave)
    );

    EquivalentTrigger #(
        .CLK_FREQ(200_000_000),
        .DELTA_T(5)
    ) et1(
        .clk(clk_400M),
        .rstn(rstn),
        .trigger(trigger_div20),
        .eq_signal(sa_signal_100ns),
        .first_signal(first_signal_100ns)
    );

    wire first_signal_2us;
    wire sa_signal_2us;
    EquivalentTrigger #(
        .CLK_FREQ(200_000_000),
        .DELTA_T(100)
    ) et2(
        .clk(clk_400M),
        .rstn(rstn),
        .trigger(trigger_div10),
        .eq_signal(sa_signal_2us),
        .first_signal(first_signal_2us)
    );

    wire first_signal_20ms;
    wire sa_signal_20ms;
    RealtimeTrigger rt(
        .clk(clk_400M),
        .rstn(rstn),
        .trigger(trigger),
        .real_signal(sa_signal_20ms),
        .first_signal(first_signal_20ms)
    );

    reg first_signal, r_sa_signal;
    always @(*)
    begin
        case (mode)
            2'd0:
            begin
                first_signal = first_signal_20ms;
                r_sa_signal = sa_signal_20ms;
            end

            2'd1:
            begin
                first_signal = first_signal_2us;
                r_sa_signal = sa_signal_2us;
            end 

            2'd2:
            begin
                first_signal = first_signal_100ns;
                r_sa_signal = sa_signal_100ns;
            end
            default: 
            begin
                first_signal = 1'b0;
                r_sa_signal = 1'b0;
            end
        endcase
    end

    assign sa_signal = r_sa_signal;
    assign mode_led = mode;

    reg ctu_200ns_gate;
    wire ctu_200ns_done;
    CTU #(40) ctu200ns(
        .clk(clk_400M),
        .rstn(ctu_200ns_gate),
        .count(),
        .carry(ctu_200ns_done)
    );

    reg ctu_500ns_gate;
    wire ctu_500ns_done;
    CTU #(100) ctu500ns(
        .clk(clk_400M),
        .rstn(ctu_500ns_gate),
        .count(),
        .carry(ctu_500ns_done)
    );

    wire first_posedge;
    PosedgeDetector pdt(
        .clk(clk_400M),
        .rstn(rstn),
        .signal_sync(first_signal),
        .signal_posedge(first_posedge)
    );

    wire sa_negedge;
    NegedgeDetector ndt(
        .clk(clk_400M),
        .rstn(rstn),
        .signal_sync(sa_signal),
        .signal_negedge(sa_negedge)
    );

    always @(posedge clk_400M or negedge rstn)
    begin
        if (!rstn)
        begin
            ctu_200ns_gate <= 1'b0;
            ctu_500ns_gate <= 1'b0;
        end
        else
        begin
            if (first_posedge)
            begin
                ctu_500ns_gate <= 1'b1;
            end
            else
            begin
                if (ctu_500ns_done)
                begin
                    ctu_500ns_gate <= 1'b0;
                end
            end

            if (sa_negedge)
            begin
                ctu_200ns_gate <= 1'b1;
            end
            else
            begin
                if (ctu_200ns_done)
                begin
                    ctu_200ns_gate <= 1'b0;
                end
            end
        end
    end

    assign adc_signal = ctu_200ns_gate;
    assign adc_rst_signal = ctu_500ns_gate;
endmodule

module EquivalentTrigger
#(
    parameter CLK_FREQ = 200_000_000,
    parameter DELTA_T = 5  // ns
)
(
    input clk, rstn,
    input trigger,
    output eq_signal, first_signal
);
    localparam CLK_T = 1_000_000_000 / (CLK_FREQ / 1_000) ;  // ps
    localparam EQ_TRIGGER_CNT = 30 * 1000 / CLK_T;
    localparam DELTA_CNT = DELTA_T * 1000 / CLK_T;
    localparam PERIOD_CNT = 200;
    localparam PERIOD_WIDTH = $clog2(PERIOD_CNT + 1);
    localparam DELAY_WIDTH = $clog2(PERIOD_CNT * DELTA_CNT + 1);
    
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

    reg [PERIOD_WIDTH-1:0] period_idx;
	wire delay_done, trig_done;
    wire [DELAY_WIDTH-1:0] delay_load;
    assign delay_load = (
        (period_idx == 0) || ((DELTA_CNT == 1) &&(period_idx == 1))
    ) ? {DELAY_WIDTH{1'b0}} : period_idx * DELTA_CNT - 2;

    Timer #(DELAY_WIDTH) delay_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(stc == DELAY),
        .load(delay_load),
        .done(delay_done)
    );

    Timer #($clog2(EQ_TRIGGER_CNT)) trig_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(stc == TRIG),
        .load(EQ_TRIGGER_CNT - 2),
        .done(trig_done)
    );

    always @(*)
    begin
        case (stc)
            IDLE:
            begin
                if (!trigger_signal) stn = IDLE;
                else if (period_idx == PERIOD_CNT) stn = ADD;
                else if (period_idx == 0) stn = TRIG;
                else stn = DELAY;
            end
            DELAY:
            begin
                if (delay_done || ((DELTA_CNT == 1) && (period_idx == 1))) stn = TRIG;
                else stn = DELAY;
            end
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
                    period_idx <= (stn == IDLE ? (period_idx == PERIOD_CNT ? 0 : period_idx + 1'b1) : period_idx);
                end

                default: 
                begin
                    period_idx <= period_idx;
                end
            endcase
        end
    end

    // assign eq_signal = period_idx == 0 ? (trigger && (stc != ADD && stc != TRIG)) : (stc == TRIG);

    reg r_eq_signal;
    always @(posedge clk or negedge rstn)
    begin
        if (!rstn) r_eq_signal <= 1'b0;
        else r_eq_signal <= (stn == TRIG);
    end

    assign eq_signal = r_eq_signal;
    assign first_signal = r_eq_signal && (period_idx == 0);
endmodule

module RealtimeTrigger
#(
    parameter CLK_FREQ = 200_000_000
)
(
    input clk, rstn,
    input trigger,
    output real_signal, first_signal
);
    localparam CLK_T = 1_000_000_000 / (CLK_FREQ / 1_000) ;  // ps
    localparam RL_TRIGGER_CNT = 40 * 1000 / CLK_T;
    localparam PERIOD_CNT = 200;

    wire trigger_sync;
    SignalSync ss(
        .clk(clk),
        .rstn(rstn),
        .signal(trigger),
        .signal_sync(trigger_sync)
    );

    wire trigger_posedge;
    PosedgeDetector pdt(
        .clk(clk),
        .rstn(rstn),
        .signal_sync(trigger_sync),
        .signal_posedge(trigger_posedge)
    );

    localparam IDLE = 2'd0, TRIG = 2'd1, ADD = 2'd2, CD = 2'd3;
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

    wire delay_done;
    reg delay_gate;
    Timer #(20) delay_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(delay_gate),
        .load(199_999),
        .done(delay_done)
    );

    wire trig_done;
    Timer #($clog2(RL_TRIGGER_CNT)) trig_timer(
        .clk(clk),
        .rstn(rstn),
        .gate(stc == TRIG),
        .load(RL_TRIGGER_CNT - 1),
        .done(trig_done)
    );

    always @(*)
    begin
        case (stc)
            IDLE: stn = trigger_posedge ? TRIG : IDLE;
            TRIG: stn = trig_done ? ADD : TRIG;
            ADD: stn = delay_done ? (period_idx == PERIOD_CNT ? CD : TRIG) : ADD;
            CD: stn = delay_done ? IDLE : CD;
            default: stn = IDLE;
        endcase
    end

    always @(posedge clk or negedge rstn)
    begin
        if (!rstn)
        begin
            delay_gate <= 1'b0;
            period_idx <= 0;
        end
        else
        begin
            case (stc)
                IDLE:
                begin
                    delay_gate <= 1'b0;
                    period_idx <= 0;
                end

                TRIG:
                begin
                    delay_gate <= 1'b1;
                    period_idx <= stn == ADD ? period_idx + 1 : period_idx;
                end

                ADD:
                begin
                    delay_gate <= 1'b1;
                    period_idx <= period_idx;
                end

                CD:
                begin
                    delay_gate <= 1'b1;
                    period_idx <= 0;
                end

                default: 
                begin
                    delay_gate <= delay_gate;
                    period_idx <= period_idx;
                end
            endcase
        end
    end

    assign first_signal = stc == IDLE && stn == TRIG;
    assign real_signal = stc == TRIG;
endmodule
