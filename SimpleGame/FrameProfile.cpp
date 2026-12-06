#include "stdafx.h"
#include "FrameProfile.h"
#include <iomanip>
#include <ostream>

void WriteFrameProfileHeader(std::ostream& frameProfile,bool profilePresent,bool profileStages) {
    frameProfile << "seconds,frame_ms,events_ms,update_ms,render_ms,swap_ms,monitor_ms,hud_ms,player_x,player_y,camera_x,camera_y,background_revision,gpu_render_ms,outstanding_gpu_queries";
    if(profilePresent)
    	frameProfile << ",present_probe_ms,prev_gpu_ready_at_render,prev_gpu_ready_at_swap,prev_gpu_ready_after_swap,gpu_ready_after_swap,gpu_ready_at_swap"
    		<< ",gpu_query_readback_ms,pre_swap_probe_ms,post_swap_probe_ms,swap_start_interval_ms,swap_thread_cycles,swap_cpu_before,swap_cpu_after,submit_flush_ms";
    if(profileStages)
    	frameProfile << ",setup_ms,background_prepare_ms,ground_ms,background_draw_ms,actors_ms,frame_end_ms"
    		<< ",batch_setup_ms,vao_query_ms,vbo_upload_ms,batch_draw_ms,postprocess_ms"
    		<< ",event_wndproc_ms,event_max_message_ms,event_messages,event_queue_messages,event_max_msg,event_max_window,event_last_queued_msg"
    		<< ",event_movement_queue_ms,event_movement_dispatch_ms,event_glfw_poll_ms,event_movement_keydowns,event_queued_keys,event_queued_chars"
    		<< ",hud_wndproc_ms,hud_max_message_ms,hud_max_msg,hud_max_window,dialogue_update_ms,status_update_ms,dialogue_visibility_changed,gpu_background_ms,background_triangles,model_draws,model_triangles";
    frameProfile << '\n' << std::fixed << std::setprecision(6);
}

void WriteFrameProfileRows(std::ostream& frameProfile,bool profilePresent,bool profileStages,
    const std::vector<FrameSample>& frames,const std::vector<StageSample>& stages) {
    for(size_t i=0;i<frames.size();++i) {
    	const auto& s=frames[i];
    	frameProfile << s.time << ',' << s.frame*1000 << ',' << s.events*1000 << ',' << s.update*1000 << ','
    		<< s.render*1000 << ',' << s.swap*1000 << ',' << s.monitoring*1000 << ',' << s.hud*1000;
    	for(float p:s.positions) frameProfile << ',' << p;
    	frameProfile << ',' << s.backgroundRevision << ',' << s.gpuRenderMs << ',' << s.outstandingGpuQueries;
    	if(profilePresent)
    		frameProfile << ',' << s.presentProbeMs << ',' << s.previousGpuReadyAtRender << ','
    			<< s.previousGpuReadyAtSwap << ',' << s.previousGpuReadyAfterSwap << ',' << s.currentGpuReadyAfterSwap
    			<< ',' << s.currentGpuReadyAtSwap << ',' << s.queryReadbackMs << ',' << s.preSwapProbeMs
    			<< ',' << s.postSwapProbeMs << ',' << s.swapStartIntervalMs << ',' << s.swapThreadCycles
    			<< ',' << s.swapCpuBefore << ',' << s.swapCpuAfter << ',' << s.flushMs;
    	if(profileStages) {
    		const auto& t=stages[i];
    		frameProfile << ',' << t.world.setupMs << ',' << t.world.backgroundPreparationMs << ',' << t.world.groundMs
    			<< ',' << t.world.backgroundDrawMs << ',' << t.world.actorsMs << ',' << t.world.frameEndMs
    			<< ',' << t.submission.batchSetupMs << ',' << t.submission.vaoQueryMs << ',' << t.submission.bufferUploadMs
    			<< ',' << t.submission.batchDrawMs << ',' << t.submission.postMs
    			<< ',' << t.events.handledMs << ',' << t.events.slowestMs << ',' << t.events.messageCount << ',' << t.events.queuedCount
    			<< ',' << t.events.slowestMessage << ',' << t.events.slowestWindow << ',' << t.events.lastQueuedMessage
    			<< ',' << t.movementPoll.queueMs << ',' << t.movementPoll.dispatchMs << ',' << t.movementPoll.glfwMs
    			<< ',' << t.movementPoll.movementKeydowns << ',' << t.events.queuedKeys << ',' << t.events.queuedCharacters
    			<< ',' << t.hud.handledMs << ',' << t.hud.slowestMs << ',' << t.hud.slowestMessage << ',' << t.hud.slowestWindow
    			<< ',' << t.dialogueMs << ',' << t.statusMs << ',' << t.dialogueChanged
    			<< ',' << t.gpuBackgroundMs << ',' << t.backgroundTriangles << ',' << t.modelDraws << ',' << t.modelTriangles;
    	}
    	frameProfile << '\n';
    }
}
